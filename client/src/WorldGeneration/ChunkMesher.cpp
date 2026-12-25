#include <WorldGeneration/ChunkMesher.hpp>
#include <glm/glm.hpp>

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

            static constexpr int index(int x, int y, int z) { return ((y + 1) * PADDED + z + 1) * PADDED + x + 1; }
            // How far the index moves for a step in some direction. Adding is all a lookup next door needs.
            static constexpr int step(glm::ivec3 offset) { return (offset.y * PADDED + offset.z) * PADDED + offset.x; }

            Block operator[](int index) const { return blocks[index]; }

        private:

            static constexpr int PADDED = Section::SIZE + 2;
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

    // The corners of each face in block coordinates, in the order top left, top right, bottom right,
    // bottom left. FACE_CORNERS in vertexWorld.glsl is the same table.
    constexpr glm::ivec3 FACE_CORNERS[6][4] = {
        {{0, 1, 1}, {1, 1, 1}, {1, 0, 1}, {0, 0, 1}}, // FORWARD
        {{1, 1, 0}, {0, 1, 0}, {0, 0, 0}, {1, 0, 0}}, // BACKWARD
        {{0, 1, 0}, {0, 1, 1}, {0, 0, 1}, {0, 0, 0}}, // LEFT
        {{1, 1, 1}, {1, 1, 0}, {1, 0, 0}, {1, 0, 1}}, // RIGHT
        {{0, 1, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}}, // UP
        {{0, 0, 1}, {1, 0, 1}, {1, 0, 0}, {0, 0, 0}}, // DOWN
    };
    constexpr glm::ivec3 NORMALS[6] = {{0, 0, 1}, {0, 0, -1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}};

    // For each corner of each face, the index steps from the block to the three blocks that can shade
    // it: the two along the edges that meet there, and the one diagonally between them. All three lie
    // in the layer in front of the face.
    struct CornerSteps { int side1, side2, diagonal; };
    struct FaceSteps {
        int normal;
        std::array<CornerSteps, 4> corners;
    };
    constexpr std::array<FaceSteps, 6> FACE_STEPS = [] {
        std::array<FaceSteps, 6> result{};
        for (int direction = 0; direction < 6; direction++) {
            const glm::ivec3 normal = NORMALS[direction];
            result[direction].normal = PaddedBlocks::step(normal);
            for (int corner = 0; corner < 4; corner++) {
                // From the middle of the block towards the corner, without the part along the normal
                const glm::ivec3 outward = FACE_CORNERS[direction][corner] * 2 - 1;
                const glm::ivec3 first = normal.x != 0 ? glm::ivec3(0, outward.y, 0) : glm::ivec3(outward.x, 0, 0);
                const glm::ivec3 second = normal.z != 0 ? glm::ivec3(0, outward.y, 0) : glm::ivec3(0, 0, outward.z);
                result[direction].corners[corner] = {PaddedBlocks::step(normal + first), PaddedBlocks::step(normal + second),
                                                     PaddedBlocks::step(normal + first + second)};
            }
        }
        return result;
    }();

    // 0 is fully lit, 3 is a corner between two solid blocks.
    uint32_t cornerOcclusion(const PaddedBlocks& blocks, int index, const CornerSteps& steps) {
        const bool side1 = isSolid(blocks[index + steps.side1]);
        const bool side2 = isSolid(blocks[index + steps.side2]);
        if (side1 && side2) return 3;
        return side1 + side2 + isSolid(blocks[index + steps.diagonal]);
    }

}

SectionMesh meshSection(const SectionNeighbourhood& neighbourhood) {

    SectionMesh mesh;
    if (hasNoFaces(neighbourhood)) return mesh;
    const PaddedBlocks blocks(neighbourhood);

    for (int direction = 0; direction < 6; direction++) {
        const FaceSteps& steps = FACE_STEPS[direction];
        for (int y = 0; y < Section::SIZE; y++) {
            for (int z = 0; z < Section::SIZE; z++) {
                for (int x = 0; x < Section::SIZE; x++) {

                    const int index = PaddedBlocks::index(x, y, z);
                    const Block block = blocks[index];
                    if (block == Block::AIR) continue;
                    // A solid block is visible through air and water, water only through air.
                    const Block inFront = blocks[index + steps.normal];
                    const bool isVisible = isSolid(block) ? !isSolid(inFront) : inFront == Block::AIR;
                    if (!isVisible) continue;

                    uint32_t occlusion = 0;
                    for (int corner = 0; corner < 4; corner++) occlusion |= cornerOcclusion(blocks, index, steps.corners[corner]) << (corner * 2);
                    const Direction side = static_cast<Direction>(direction);
                    (isSolid(block) ? mesh.opaque : mesh.transparent)
                        .push_back(packFace(x, y, z, side, occlusion, getTextureID(block, side), FULL_SKY_LIGHT));

                }
            }
        }
    }
    return mesh;

}
