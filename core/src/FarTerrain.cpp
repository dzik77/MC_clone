#include <FarTerrain.hpp>
#include <PacketType.hpp>

namespace FarTerrain {

    std::vector<uint8_t> encode(const Tile& tile) {
        FarTilePacketHeader header;
        header.level = static_cast<uint8_t>(tile.id.level);
        header.x = tile.id.position.x;
        header.z = tile.id.position.y;
        std::vector<uint8_t> bytes(sizeof(header) + tile.cells.size() * 3 + tile.climate.size() * 3);
        std::memcpy(bytes.data(), &header, sizeof(header));
        uint8_t* out = bytes.data() + sizeof(header);
        for (const Cell& cell : tile.cells) {
            *out++ = static_cast<uint8_t>(cell.height & 0xFF);
            *out++ = static_cast<uint8_t>(cell.height >> 8);
            *out++ = static_cast<uint8_t>(cell.block);
        }
        for (const Tile::Climate& climate : tile.climate) {
            *out++ = climate.temperature;
            *out++ = climate.humidity;
            *out++ = static_cast<uint8_t>(climate.biome);
        }
        return bytes;
    }

    std::shared_ptr<Tile> decode(const uint8_t* data, size_t length) {
        FarTilePacketHeader header;
        auto tile = std::make_shared<Tile>();
        if (length < sizeof(header)) return nullptr;
        std::memcpy(static_cast<void*>(&header), data, sizeof(header));
        if (header.level >= LEVELS) return nullptr;
        const int64_t furthest = 1'000'000'000 / sizeOf(header.level); // tiles; the blocks still fit into an int
        if (std::abs(static_cast<int64_t>(header.x)) > furthest || std::abs(static_cast<int64_t>(header.z)) > furthest) return nullptr;
        tile->id = {header.level, {header.x, header.z}};
        tile->climate.resize(header.level == CLIMATE_LEVEL ? CELLS * CELLS : 0);
        if (length != sizeof(header) + tile->cells.size() * 3 + tile->climate.size() * 3) return nullptr;
        data += sizeof(header);
        for (Cell& cell : tile->cells) {
            cell.height = static_cast<uint16_t>(data[0] | data[1] << 8);
            cell.block = static_cast<Block>(data[2]);
            if (cell.height >= WorldConfig::MAX_HEIGHT || !isKnownBlock(cell.block)) return nullptr;
            data += 3;
        }
        for (Tile::Climate& climate : tile->climate) {
            climate = {data[0], data[1], static_cast<Biome>(data[2])};
            if (climate.biome >= Biome::COUNT) return nullptr;
            data += 3;
        }
        return tile;
    }

}
