#include <WorldGeneration/ChunkMesher.hpp>
#include <WorldGeneration/Chunk.hpp>

namespace {

    // The section with one layer of the surrounding blocks on every side, as a plain array. Copying it
    // once is much cheaper than finding the right section again for each of the many lookups.
    class PaddedBlocks {
        public:

            explicit PaddedBlocks(const SectionNeighbourhood& neighbourhood) {
                constexpr int LAST = Section::SIZE - 1;
                Section::Blocks center;
                neighbourhood.at(0, 0, 0)->copyTo(center);
                for (int y = -1; y <= Section::SIZE; y++) {
                    for (int z = -1; z <= Section::SIZE; z++) {
                        const int dy = y < 0 ? -1 : y > LAST, dz = z < 0 ? -1 : z > LAST;
                        for (int x = -1; x <= Section::SIZE; x++) {
                            const int dx = x < 0 ? -1 : x > LAST;
                            if (dx == 0 && dy == 0 && dz == 0) {
                                blocks[index(x, y, z)] = center[Section::index(x, y, z)];
                                continue;
                            }
                            const SectionPtr& section = neighbourhood.at(dx, dy, dz);
                            blocks[index(x, y, z)] = section ? section->get(x & LAST, y & LAST, z & LAST) : Block::AIR;
                        }
                    }
                }
            }

            Block get(int x, int y, int z) const { return blocks[index(x, y, z)]; }

        private:

            static constexpr int PADDED = Section::SIZE + 2;
            static constexpr int index(int x, int y, int z) { return ((y + 1) * PADDED + z + 1) * PADDED + x + 1; }
            std::array<Block, PADDED * PADDED * PADDED> blocks;
    };

    // Sections of only air, and solid sections buried in solid ones, have no visible face.
    bool hasNoFaces(const SectionNeighbourhood& neighbourhood) {
        const Section& center = *neighbourhood.at(0, 0, 0);
        if (!center.isUniform()) return false;
        if (center.get(0, 0, 0) == Block::AIR) return true;
        if (!isSolid(center.get(0, 0, 0))) return false;
        for (const auto& [dx, dy, dz] : {std::array{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}}) {
            const SectionPtr& section = neighbourhood.at(dx, dy, dz);
            if (!section || !section->isUniform() || !isSolid(section->get(0, 0, 0))) return false;
        }
        return true;
    }

}

SectionMesh meshSection(const SectionNeighbourhood& neighbourhood) {

    SectionMesh mesh;
    if (hasNoFaces(neighbourhood)) return mesh;
    const PaddedBlocks blocks(neighbourhood);

    auto vertexAO = [&](int side1X, int side1Y, int side1Z,
                        int side2X, int side2Y, int side2Z,
                        int cornerX, int cornerY, int cornerZ) -> int {
        bool s1 = isSolid(blocks.get(side1X, side1Y, side1Z));
        bool s2 = isSolid(blocks.get(side2X, side2Y, side2Z));
        bool c = isSolid(blocks.get(cornerX, cornerY, cornerZ));
        return calculateVertexAO(s1, s2, c);
    };

    auto shouldAddFace = [](Block currentBlock, Block neighborBlock) -> bool {
        if (isSolid(currentBlock)) {
            return neighborBlock == Block::AIR || isTransparent(neighborBlock);
        }
        if (isTransparent(currentBlock)) {
            return neighborBlock == Block::AIR;
        }
        return false;
    };
    
    for (int x = 0; x < WorldConfig::CHUNK_SIZE; x++){
        for (int y = 0; y < WorldConfig::CHUNK_SIZE; y++){
            for (int z = 0; z < WorldConfig::CHUNK_SIZE; z++){
                Block currentBlock = blocks.get(x, y, z);
                if (currentBlock == Block::AIR) continue;

                std::vector<uint32_t>* targetVertices = nullptr;
                std::vector<uint16_t>* targetIndices = nullptr;

                if (isSolid(currentBlock)) {
                    targetVertices = &mesh.verticesOpaque;
                    targetIndices = &mesh.indiciesOpaque;
                } else if (isTransparent(currentBlock)) {
                    targetVertices = &mesh.verticesTransparent;
                    targetIndices = &mesh.indiciesTransparent;
                } else {
                    continue;
                }

                // LEFT
                Block leftNeighbor = blocks.get(x - 1, y, z);
                if (shouldAddFace(currentBlock, leftNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x-1, y+1, z, x-1, y, z-1, x-1, y+1, z-1);
                    int ao1 = vertexAO(x-1, y+1, z, x-1, y, z+1, x-1, y+1, z+1);
                    int ao2 = vertexAO(x-1, y-1, z, x-1, y, z+1, x-1, y-1, z+1);
                    int ao3 = vertexAO(x-1, y-1, z, x-1, y, z-1, x-1, y-1, z-1);
                    targetVertices->emplace_back(create_vertex(x,y+1,z,getTextureID(currentBlock, Direction::LEFT), (int)Direction::LEFT, 0, ao0));   // TL
                    targetVertices->emplace_back(create_vertex(x,y+1,z+1,getTextureID(currentBlock, Direction::LEFT), (int)Direction::LEFT, 1, ao1)); // TR
                    targetVertices->emplace_back(create_vertex(x,y,z+1,getTextureID(currentBlock, Direction::LEFT), (int)Direction::LEFT, 2, ao2));   // BR
                    targetVertices->emplace_back(create_vertex(x,y,z,getTextureID(currentBlock, Direction::LEFT), (int)Direction::LEFT, 3, ao3));     // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }

                // RIGHT
                Block rightNeighbor = blocks.get(x + 1, y, z);
                if (shouldAddFace(currentBlock, rightNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x+1, y+1, z, x+1, y, z+1, x+1, y+1, z+1);
                    int ao1 = vertexAO(x+1, y+1, z, x+1, y, z-1, x+1, y+1, z-1);
                    int ao2 = vertexAO(x+1, y-1, z, x+1, y, z-1, x+1, y-1, z-1);
                    int ao3 = vertexAO(x+1, y-1, z, x+1, y, z+1, x+1, y-1, z+1);
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z+1,getTextureID(currentBlock, Direction::RIGHT), (int)Direction::RIGHT, 0, ao0)); // TL
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z,getTextureID(currentBlock, Direction::RIGHT), (int)Direction::RIGHT, 1, ao1));   // TR
                    targetVertices->emplace_back(create_vertex(x+1,y,z,getTextureID(currentBlock, Direction::RIGHT), (int)Direction::RIGHT, 2, ao2));     // BR
                    targetVertices->emplace_back(create_vertex(x+1,y,z+1,getTextureID(currentBlock, Direction::RIGHT), (int)Direction::RIGHT, 3, ao3));   // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }

                // DOWN
                Block downNeighbor = blocks.get(x, y - 1, z);
                if (shouldAddFace(currentBlock, downNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x-1, y-1, z, x, y-1, z+1, x-1, y-1, z+1);
                    int ao1 = vertexAO(x+1, y-1, z, x, y-1, z+1, x+1, y-1, z+1);
                    int ao2 = vertexAO(x+1, y-1, z, x, y-1, z-1, x+1, y-1, z-1);
                    int ao3 = vertexAO(x-1, y-1, z, x, y-1, z-1, x-1, y-1, z-1);
                    targetVertices->emplace_back(create_vertex(x,y,z+1,getTextureID(currentBlock, Direction::DOWN), (int)Direction::DOWN, 0, ao0));   // TL
                    targetVertices->emplace_back(create_vertex(x+1,y,z+1,getTextureID(currentBlock, Direction::DOWN), (int)Direction::DOWN, 1, ao1)); // TR
                    targetVertices->emplace_back(create_vertex(x+1,y,z,getTextureID(currentBlock, Direction::DOWN), (int)Direction::DOWN, 2, ao2));   // BR
                    targetVertices->emplace_back(create_vertex(x,y,z,getTextureID(currentBlock, Direction::DOWN), (int)Direction::DOWN, 3, ao3));     // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }

                // UP
                Block upNeighbor = blocks.get(x, y + 1, z);
                if (shouldAddFace(currentBlock, upNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x-1, y+1, z, x, y+1, z-1, x-1, y+1, z-1);
                    int ao1 = vertexAO(x+1, y+1, z, x, y+1, z-1, x+1, y+1, z-1);
                    int ao2 = vertexAO(x+1, y+1, z, x, y+1, z+1, x+1, y+1, z+1);
                    int ao3 = vertexAO(x-1, y+1, z, x, y+1, z+1, x-1, y+1, z+1);
                    targetVertices->emplace_back(create_vertex(x,y+1,z,getTextureID(currentBlock, Direction::UP), (int)Direction::UP, 0, ao0));     // TL
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z,getTextureID(currentBlock, Direction::UP), (int)Direction::UP, 1, ao1));   // TR
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z+1,getTextureID(currentBlock, Direction::UP), (int)Direction::UP, 2, ao2)); // BR
                    targetVertices->emplace_back(create_vertex(x,y+1,z+1,getTextureID(currentBlock, Direction::UP), (int)Direction::UP, 3, ao3));   // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }

                // BACKWARD
                Block backNeighbor = blocks.get(x, y, z - 1);
                if (shouldAddFace(currentBlock, backNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x+1, y, z-1, x, y+1, z-1, x+1, y+1, z-1);
                    int ao1 = vertexAO(x-1, y, z-1, x, y+1, z-1, x-1, y+1, z-1);
                    int ao2 = vertexAO(x-1, y, z-1, x, y-1, z-1, x-1, y-1, z-1);
                    int ao3 = vertexAO(x+1, y, z-1, x, y-1, z-1, x+1, y-1, z-1);
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z,getTextureID(currentBlock, Direction::BACKWARD), (int)Direction::BACKWARD, 0, ao0)); // TL
                    targetVertices->emplace_back(create_vertex(x,y+1,z,getTextureID(currentBlock, Direction::BACKWARD), (int)Direction::BACKWARD, 1, ao1));   // TR
                    targetVertices->emplace_back(create_vertex(x,y,z,getTextureID(currentBlock, Direction::BACKWARD), (int)Direction::BACKWARD, 2, ao2));     // BR
                    targetVertices->emplace_back(create_vertex(x+1,y,z,getTextureID(currentBlock, Direction::BACKWARD), (int)Direction::BACKWARD, 3, ao3));   // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }

                // FORWARD
                Block frontNeighbor = blocks.get(x, y, z + 1);
                if (shouldAddFace(currentBlock, frontNeighbor)){
                    uint32_t idx = targetVertices->size();
                    int ao0 = vertexAO(x-1, y, z+1, x, y+1, z+1, x-1, y+1, z+1);
                    int ao1 = vertexAO(x+1, y, z+1, x, y+1, z+1, x+1, y+1, z+1);
                    int ao2 = vertexAO(x+1, y, z+1, x, y-1, z+1, x+1, y-1, z+1);
                    int ao3 = vertexAO(x-1, y, z+1, x, y-1, z+1, x-1, y-1, z+1);
                    targetVertices->emplace_back(create_vertex(x,y+1,z+1,getTextureID(currentBlock, Direction::FORWARD), (int)Direction::FORWARD, 0, ao0)); // TL
                    targetVertices->emplace_back(create_vertex(x+1,y+1,z+1,getTextureID(currentBlock, Direction::FORWARD), (int)Direction::FORWARD, 1, ao1)); // TR
                    targetVertices->emplace_back(create_vertex(x+1,y,z+1,getTextureID(currentBlock, Direction::FORWARD), (int)Direction::FORWARD, 2, ao2));   // BR
                    targetVertices->emplace_back(create_vertex(x,y,z+1,getTextureID(currentBlock, Direction::FORWARD), (int)Direction::FORWARD, 3, ao3));     // BL
                    
                    if (ao0 + ao2 < ao1 + ao3) {
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx); targetIndices->push_back(idx + 3);
                        targetIndices->push_back(idx + 1); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                    } else {
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 3); targetIndices->push_back(idx + 2);
                        targetIndices->push_back(idx); targetIndices->push_back(idx + 2); targetIndices->push_back(idx + 1);
                    }
                }
            }
        }
    }

    return mesh;

}
