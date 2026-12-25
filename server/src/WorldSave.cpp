#include <WorldSave.hpp>
#include <ByteStream.hpp>
#include <ChunkCompression.hpp>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>

namespace {

    constexpr uint32_t REGION_MAGIC = 0x5247434D; // "MCGR"
    constexpr uint32_t PLAYERS_MAGIC = 0x5047434D; // "MCGP"
    constexpr uint16_t FORMAT_VERSION = 1;

    std::vector<uint8_t> readFile(const std::filesystem::path& file) {
        std::ifstream stream(file, std::ios::binary);
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    // A file that cannot be read is kept under another name. It might still be repaired, and the next
    // save must not overwrite it.
    void setAside(const std::filesystem::path& file) {
        std::cerr << "Warning: " << file << " is damaged. It is kept as " << file.filename() << ".damaged" << std::endl;
        std::filesystem::rename(file, file.string() + ".damaged");
    }

}

WorldSave::WorldSave(std::filesystem::path folder, int seed) : folder(std::move(folder)), seed(seed) {
    if (this->folder.empty()) return;
    std::filesystem::create_directories(this->folder / "regions");

    const std::filesystem::path settings = this->folder / "world.txt";
    if (std::filesystem::exists(settings)) {
        std::ifstream file(settings);
        std::string key;
        int version = 0, savedSeed = 0;
        file >> key >> version >> key >> savedSeed;
        if (!file || version != FORMAT_VERSION) throw std::runtime_error("Cannot read " + settings.string());
        this->seed = savedSeed;
    } else {
        const std::string text = "version " + std::to_string(FORMAT_VERSION) + "\nseed " + std::to_string(seed) + "\n";
        writeFile(settings, {text.begin(), text.end()});
    }

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(this->folder / "regions")) {
        if (entry.path().extension() == ".region") files.push_back(entry.path());
    }
    for (const auto& file : files) loadRegion(file);
    loadPlayers();
}

WorldSave::~WorldSave() {
    saveChanges();
    waitUntilWritten();
}

void WorldSave::waitUntilWritten() {
    while (!writer.isIdle()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

// ---------------------------------------------------------------------------------------------
// In memory
// ---------------------------------------------------------------------------------------------

void WorldSave::storeSection(glm::ivec2 column, int height, SectionPtr section) {
    Region& region = regions[regionOf(column)];
    region.columns[column][height] = std::move(section);
    region.hasChanged = true;
}

WorldSave::EditedSections WorldSave::getEdits(glm::ivec2 column) const {
    auto region = regions.find(regionOf(column));
    if (region == regions.end()) return {};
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

// ---------------------------------------------------------------------------------------------
// On disk
// ---------------------------------------------------------------------------------------------

void WorldSave::saveChanges() {
    if (folder.empty()) return;
    for (auto& [position, region] : regions) {
        if (!region.hasChanged) continue;
        region.hasChanged = false;
        const std::filesystem::path file = folder / "regions" / (std::to_string(position.x) + "." + std::to_string(position.y) + ".region");
        // The copy holds pointers to the sections, not the blocks.
        writer.submit({0, 0}, [file, copy = region] { writeFile(file, packRegion(copy)); });
    }
    if (havePlayersChanged) {
        havePlayersChanged = false;
        writer.submit({0, 0}, [file = folder / "players.dat", copy = players] {
            ByteWriter out;
            out.write(PLAYERS_MAGIC);
            out.write(FORMAT_VERSION);
            out.write(static_cast<uint32_t>(copy.size()));
            for (const auto& [name, record] : copy) {
                out.writeString(name);
                out.write(record);
            }
            writeFile(file, out.bytes);
        });
    }
}

void WorldSave::writeFile(const std::filesystem::path& file, const std::vector<uint8_t>& bytes) {
    const std::filesystem::path temporary = file.string() + ".tmp";
    {
        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (!stream) {
            std::cerr << "Error: could not write " << temporary << ". The last changes are not saved." << std::endl;
            return;
        }
    }
    std::error_code error;
    std::filesystem::rename(temporary, file, error);
    if (error) std::cerr << "Error: could not write " << file << ": " << error.message() << std::endl;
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

void WorldSave::loadRegion(const std::filesystem::path& file) {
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
    }
    if (!isValid || !in.isComplete()) return setAside(file);
    players = std::move(loaded);
}
