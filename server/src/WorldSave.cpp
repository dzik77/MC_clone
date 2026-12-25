#include <WorldSave.hpp>
#include <algorithm>
#include <cmath>
#include <ByteStream.hpp>
#include <ChunkCompression.hpp>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

#ifdef __unix__
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#elif defined(_WIN32)
#include <WindowsHeaders.hpp>
#endif

namespace {

    constexpr uint32_t REGION_MAGIC = 0x5247434D; // "MCGR"
    constexpr uint32_t PLAYERS_MAGIC = 0x5047434D; // "MCGP"
    constexpr uint32_t BEDS_MAGIC = 0x4247434D;    // "MCGB"
    constexpr uint16_t FORMAT_VERSION = 5;

    std::vector<uint8_t> readFile(const std::filesystem::path& file) {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    // A file that cannot be read is kept under another name. It might still be repaired, and the next
    // save must not overwrite it.
    void setAside(const std::filesystem::path& file) {
        std::filesystem::path kept = file.string() + ".damaged";
        for (int number = 2; std::filesystem::exists(kept); number++) kept = file.string() + ".damaged" + std::to_string(number);
        std::cerr << "Warning: " << file << " is damaged. It is kept as " << kept.filename() << std::endl;
        std::filesystem::rename(file, kept);
    }

}

WorldSave::WorldSave(std::filesystem::path folder, int seed) : folder(std::move(folder)), seed(seed) {
    if (this->folder.empty()) return;
    for (DimensionId dimension = 0; dimension < Dimension::COUNT; dimension++) std::filesystem::create_directories(folderOf(dimension));
    lockFolder();

    const std::filesystem::path settings = this->folder / "world.txt";
    if (std::filesystem::exists(settings)) {
        std::ifstream file(settings);
        std::string key;
        int version = 0, savedSeed = 0;
        file >> key >> version >> key >> savedSeed >> key >> worldTime;
        if (!file || version != FORMAT_VERSION) {
            throw std::runtime_error("The world in " + this->folder.string() + " was made by another version of the game (or world.txt is damaged).");
        }
        this->seed = savedSeed;
    } else {
        if (!writeFile(settings, packSettings())) throw std::runtime_error("Cannot write to " + this->folder.string());
    }

    for (DimensionId dimension = 0; dimension < Dimension::COUNT; dimension++) {
        std::vector<std::filesystem::path> files;
        for (const auto& entry : std::filesystem::directory_iterator(folderOf(dimension))) {
            if (entry.path().extension() == ".region") files.push_back(entry.path());
        }
        for (const auto& file : files) loadRegion(regions[dimension], file);
    }
    loadPlayers();
    loadBeds();
}

std::filesystem::path WorldSave::folderOf(DimensionId dimension) const {
    constexpr const char* NAMES[Dimension::COUNT] = {"regions", "regions-offices", "regions-pools", "regions-street"};
    return folder / NAMES[dimension];
}

WorldSave::~WorldSave() {
    saveChanges();
    waitUntilWritten();
#ifdef __unix__
    if (lockFile >= 0) close(lockFile);
#elif defined(_WIN32)
    if (lockHandle) CloseHandle(lockHandle);
#endif
}

// Two servers on one folder would overwrite each other's buildings. The system gives the lock back
// when the program ends, however it ends.
void WorldSave::lockFolder() {
#ifdef __unix__
    lockFile = open((folder / "lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (lockFile < 0 || flock(lockFile, LOCK_EX | LOCK_NB) != 0) {
        if (lockFile >= 0) close(lockFile);
        throw std::runtime_error("The world " + folder.string() + " is already open in another server.");
    }
#elif defined(_WIN32)
    // Opened without sharing: nobody else can open the file until this program ends.
    const HANDLE handle = CreateFileW((folder / "lock").wstring().c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("The world " + folder.string() + " is already open in another server.");
    lockHandle = handle;
#endif
}

void WorldSave::waitUntilWritten() {
    while (!writer.isIdle()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// ---------------------------------------------------------------------------------------------
// In memory
// ---------------------------------------------------------------------------------------------

void WorldSave::storeSection(DimensionId dimension, glm::ivec2 column, int height, SectionPtr section) {
    Region& region = regions[dimension][regionOf(column)];
    region.columns[column][height] = std::move(section);
    region.hasChanged = true;
}

WorldSave::EditedSections WorldSave::getEdits(DimensionId dimension, glm::ivec2 column) const {
    auto region = regions[dimension].find(regionOf(column));
    if (region == regions[dimension].end()) return {};
    auto edits = region->second.columns.find(column);
    return edits == region->second.columns.end() ? EditedSections() : edits->second;
}

void WorldSave::storePlayer(const std::string& name, const PlayerRecord& record) {
    players[name] = record;
    havePlayersChanged = true;
}

std::optional<PlayerRecord> WorldSave::findPlayer(const std::string& name) const {
    auto it = players.find(name);
    return it == players.end() ? std::nullopt : std::optional(it->second);
}

void WorldSave::storeBed(const std::string& name, const BedRecord& bed) {
    beds[name] = bed;
    havePlayersChanged = true;
}

std::optional<BedRecord> WorldSave::findBed(const std::string& name) const {
    const auto it = beds.find(name);
    return it == beds.end() ? std::nullopt : std::optional(it->second);
}

void WorldSave::forgetBedsAt(glm::ivec3 position) {
    if (std::erase_if(beds, [&](const auto& bed) { return bed.second.position == position; }) > 0) havePlayersChanged = true;
}

void WorldSave::storeItems(std::vector<ItemRecord> records) {
    if (records.empty() && items.empty()) return;
    items = std::move(records);
    havePlayersChanged = true;
}

// ---------------------------------------------------------------------------------------------
// On disk
// ---------------------------------------------------------------------------------------------

void WorldSave::saveChanges() {
    if (folder.empty()) return;
    // What could not be written last time (a full disk, for example) is tried again.
    {
        std::lock_guard<std::mutex> lock(failedMutex);
        for (const auto& [dimension, position] : failedRegions) regions[dimension][position].hasChanged = true;
        havePlayersChanged = havePlayersChanged || havePlayersFailed;
        failedRegions.clear();
        havePlayersFailed = false;
    }
    for (DimensionId dimension = 0; dimension < Dimension::COUNT; dimension++) {
        for (auto& [regionPosition, region] : regions[dimension]) {
            const glm::ivec2 position = regionPosition;
            if (!region.hasChanged) continue;
            region.hasChanged = false;
            const std::filesystem::path file = folderOf(dimension) / (std::to_string(position.x) + "." + std::to_string(position.y) + ".region");
            // The copy holds pointers to the sections, not the blocks.
            writer.submit({0, 0}, [this, file, dimension, position, copy = region] {
                if (writeFile(file, packRegion(copy))) return;
                std::lock_guard<std::mutex> lock(failedMutex);
                failedRegions.push_back({dimension, position});
            });
        }
    }
    if (havePlayersChanged) {
        havePlayersChanged = false;
        writer.submit({0, 0}, [file = folder / "world.txt", bytes = packSettings()] { writeFile(file, bytes); }); // the time
        writer.submit({0, 0}, [this, file = folder / "players.dat", copy = players, items = items] {
            ByteWriter out;
            out.write(PLAYERS_MAGIC);
            out.write(FORMAT_VERSION);
            out.write(static_cast<uint32_t>(copy.size()));
            for (const auto& [name, record] : copy) {
                out.writeString(name);
                out.write(record);
            }
            out.write(static_cast<uint32_t>(items.size()));
            for (const ItemRecord& item : items) out.write(item);
            if (writeFile(file, out.bytes)) return;
            std::lock_guard<std::mutex> lock(failedMutex);
            havePlayersFailed = true;
        });
        // A file of its own: a version of the game that knows no beds can still read the players.
        writer.submit({0, 0}, [this, file = folder / "beds.dat", copy = beds] {
            ByteWriter out;
            out.write(BEDS_MAGIC);
            out.write(static_cast<uint32_t>(copy.size()));
            for (const auto& [name, bed] : copy) {
                out.writeString(name);
                out.write(bed);
            }
            if (writeFile(file, out.bytes)) return;
            std::lock_guard<std::mutex> lock(failedMutex);
            havePlayersFailed = true;
        });
    }
}

std::vector<uint8_t> WorldSave::packSettings() const {
    const std::string text = "version " + std::to_string(FORMAT_VERSION) + "\nseed " + std::to_string(seed) + "\ntime " + std::to_string(worldTime) + "\n";
    return {text.begin(), text.end()};
}

bool WorldSave::writeFile(const std::filesystem::path& file, const std::vector<uint8_t>& bytes) {
    const std::filesystem::path temporary = file.string() + ".tmp";
    bool isWritten;
#ifdef __unix__
    // fsync waits until the disk has the content. Otherwise a power cut right after the rename could
    // leave a file with the right name and nothing in it.
    const int descriptor = open(temporary.c_str(), O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0644);
    size_t written = 0;
    while (descriptor >= 0 && written < bytes.size()) {
        const ssize_t count = write(descriptor, bytes.data() + written, bytes.size() - written);
        if (count <= 0) break;
        written += static_cast<size_t>(count);
    }
    isWritten = descriptor >= 0 && written == bytes.size() && fsync(descriptor) == 0;
    if (descriptor >= 0) close(descriptor);
#elif defined(_WIN32)
    // The same with the functions of Windows: FlushFileBuffers waits for the disk.
    const HANDLE handle = CreateFileW(temporary.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    size_t written = 0;
    while (handle != INVALID_HANDLE_VALUE && written < bytes.size()) {
        DWORD count = 0;
        const DWORD wanted = static_cast<DWORD>(std::min<size_t>(bytes.size() - written, 1 << 30));
        if (!WriteFile(handle, bytes.data() + written, wanted, &count, nullptr) || count == 0) break;
        written += count;
    }
    isWritten = handle != INVALID_HANDLE_VALUE && written == bytes.size() && FlushFileBuffers(handle);
    if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
#else
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    isWritten = static_cast<bool>(stream);
#endif
    std::error_code error;
    if (isWritten) std::filesystem::rename(temporary, file, error);
    if (isWritten && !error) return true;
    std::cerr << "Error: could not write " << file << ". It is tried again with the next save." << std::endl;
    return false;
}

std::vector<uint8_t> WorldSave::packRegion(const Region& region) {
    ByteWriter out;
    out.write(REGION_MAGIC);
    out.write(FORMAT_VERSION);
    uint32_t count = 0;
    for (const auto& [column, sections] : region.columns) count += static_cast<uint32_t>(sections.size());
    out.write(count);
    uint8_t body[ChunkCompression::MAX_BODY_SIZE];
    for (const auto& [column, sections] : region.columns) {
        for (const auto& [height, section] : sections) {
            const uint16_t length = static_cast<uint16_t>(ChunkCompression::encodeSection(*section, body));
            out.write(column);
            out.write(static_cast<uint8_t>(height));
            out.write(length);
            out.writeBytes(body, length);
        }
    }
    return out.bytes;
}

void WorldSave::loadRegion(Regions& regions, const std::filesystem::path& file) {
    const std::vector<uint8_t> bytes = readFile(file);
    ByteReader in(bytes.data(), bytes.size());
    bool isValid = in.read<uint32_t>() == REGION_MAGIC && in.read<uint16_t>() == FORMAT_VERSION;
    const uint32_t count = in.read<uint32_t>();
    std::vector<std::pair<glm::ivec3, SectionPtr>> sections;
    for (uint32_t i = 0; i < count && isValid; i++) {
        const glm::ivec2 column = in.read<glm::ivec2>();
        const int height = in.read<uint8_t>();
        const uint16_t length = in.read<uint16_t>();
        const uint8_t* body = in.take(length);
        SectionPtr section = body ? ChunkCompression::decodeSection(body, length) : nullptr;
        isValid = section && height < WorldConfig::CHUNK_COLUMN_HEIGHT;
        if (isValid) sections.push_back({{column.x, height, column.y}, std::move(section)});
    }
    if (!isValid || !in.isComplete()) return setAside(file);
    for (auto& [position, section] : sections) {
        const glm::ivec2 column(position.x, position.z);
        regions[regionOf(column)].columns[column][position.y] = std::move(section);
    }
}

namespace {
    // A file can be damaged or edited by hand. The rest of the server relies on these rules.
    bool repair(ItemStack& stack) {
        if (stack.count == 0 || !isKnownItem(stack.item)) stack = {};
        stack.count = std::min(stack.count, infoOf(stack.item).maxCount);
        return stack.count > 0;
    }
    void repair(PlayerRecord& record) {
        for (ItemStack& stack : record.inventory.slots) repair(stack);
        record.health = std::isfinite(record.health) ? std::clamp(record.health, 0.0f, 20.0f) : 20.0f;
        if (!std::isfinite(record.yaw) || !std::isfinite(record.pitch)) record.yaw = record.pitch = 0.0f;
        if (record.mode > GameMode::CREATIVE) record.mode = GameMode::SURVIVAL;
        const glm::vec3 back = record.wayBack;
        if (record.dimension >= Dimension::COUNT) {
            record.dimension = Dimension::NORMAL;
            record.position.y = -1.0f; // no valid place, so the player starts at the spawn
        }
        if (!std::isfinite(back.x) || !std::isfinite(back.y) || !std::isfinite(back.z)) record.wayBack = glm::vec3(0.0f);
    }
}

void WorldSave::loadBeds() {
    const std::filesystem::path file = folder / "beds.dat";
    if (!std::filesystem::exists(file)) return;
    const std::vector<uint8_t> bytes = readFile(file);
    ByteReader in(bytes.data(), bytes.size());
    const bool isValid = in.read<uint32_t>() == BEDS_MAGIC;
    const uint32_t count = in.read<uint32_t>();
    std::map<std::string, BedRecord> loaded;
    for (uint32_t i = 0; i < count && isValid && !in.hasFailed(); i++) {
        const std::string name = in.readString();
        const BedRecord bed = in.read<BedRecord>();
        // Nobody can reach further than this from a bed. That also sorts out numbers that are none.
        if (glm::distance(bed.feet, glm::vec3(bed.position)) < 16.0f) loaded[name] = bed;
    }
    if (!isValid || !in.isComplete()) return setAside(file);
    beds = std::move(loaded);
}

void WorldSave::loadPlayers() {
    const std::filesystem::path file = folder / "players.dat";
    if (!std::filesystem::exists(file)) return;
    const std::vector<uint8_t> bytes = readFile(file);
    ByteReader in(bytes.data(), bytes.size());
    const bool isValid = in.read<uint32_t>() == PLAYERS_MAGIC && in.read<uint16_t>() == FORMAT_VERSION;
    const uint32_t count = in.read<uint32_t>();
    std::map<std::string, PlayerRecord> loaded;
    for (uint32_t i = 0; i < count && isValid && !in.hasFailed(); i++) {
        const std::string name = in.readString();
        loaded[name] = in.read<PlayerRecord>();
        repair(loaded[name]);
    }
    const uint32_t itemCount = isValid && !in.hasFailed() ? in.read<uint32_t>() : 0;
    for (uint32_t i = 0; i < itemCount && !in.hasFailed(); i++) {
        ItemRecord record = in.read<ItemRecord>();
        ItemStack stack{record.item, record.count};
        const bool isPlace = std::isfinite(record.position.x) && std::isfinite(record.position.y) && std::isfinite(record.position.z);
        if (!repair(stack) || !isPlace || record.dimension >= Dimension::COUNT) continue;
        record.count = stack.count;
        items.push_back(record);
    }
    if (!isValid || !in.isComplete()) return setAside(file);
    players = std::move(loaded);
}
