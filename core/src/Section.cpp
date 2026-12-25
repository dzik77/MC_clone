#include <Section.hpp>
#include <algorithm>
#include <cstring>

SectionPtr Section::uniform(Block block) {
    static const std::array<SectionPtr, 256> sections = [] {
        std::array<SectionPtr, 256> all;
        for (int i = 0; i < 256; i++) {
            auto section = std::make_shared<Section>();
            section->palette = {static_cast<Block>(i)};
            section->containsLamps = infoOf(static_cast<Block>(i)).light > 0;
            all[i] = std::move(section);
        }
        return all;
    }();
    return sections[static_cast<uint8_t>(block)];
}

SectionPtr Section::fromBlocks(const Blocks& blocks) {

    constexpr uint8_t UNSEEN = 255;
    std::array<uint8_t, 256> paletteIndex;
    paletteIndex.fill(UNSEEN);
    std::vector<Block> palette;
    for (const Block block : blocks) {
        uint8_t& entry = paletteIndex[static_cast<uint8_t>(block)];
        if (entry != UNSEEN) continue;
        entry = static_cast<uint8_t>(palette.size());
        palette.push_back(block);
        if (palette.size() > 16) break;
    }
    if (palette.size() == 1) return uniform(palette[0]);

    auto section = std::make_shared<Section>();
    section->containsLamps = std::any_of(blocks.begin(), blocks.end(), [](Block block) { return infoOf(block).light > 0; });
    if (palette.size() <= 16) {
        section->bitsPerBlock = 4;
        palette.shrink_to_fit();
        section->palette = std::move(palette);
        section->data.resize(VOLUME / 2);
        for (int i = 0; i < VOLUME; i += 2) {
            section->data[i / 2] = static_cast<uint8_t>(paletteIndex[static_cast<uint8_t>(blocks[i])]
                                                        | paletteIndex[static_cast<uint8_t>(blocks[i + 1])] << 4);
        }
    } else {
        section->bitsPerBlock = 8;
        section->data.resize(VOLUME);
        std::memcpy(section->data.data(), blocks.data(), VOLUME);
    }
    return section;
}

SectionPtr Section::with(int x, int y, int z, Block block) const {
    Blocks blocks;
    copyTo(blocks);
    blocks[index(x, y, z)] = block;
    return fromBlocks(blocks);
}

void Section::copyTo(Blocks& blocks) const {
    if (bitsPerBlock == 0) {
        blocks.fill(palette[0]);
    } else if (bitsPerBlock == 4) {
        for (int i = 0; i < VOLUME; i += 2) {
            const uint8_t pair = data[i / 2];
            blocks[i] = palette[pair & 0xF];
            blocks[i + 1] = palette[pair >> 4];
        }
    } else {
        std::memcpy(blocks.data(), data.data(), VOLUME);
    }
}
