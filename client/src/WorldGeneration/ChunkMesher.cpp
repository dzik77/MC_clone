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

    // Sections of only air, and opaque sections buried in opaque ones, have no visible face.
    bool hasNoFaces(const SectionNeighbourhood& neighbourhood) {
        const Section& center = *neighbourhood.at(0, 0, 0);
        if (!center.isUniform()) return false;
        if (center.get(0, 0, 0) == Block::AIR) return true;
        if (!isOpaque(center.get(0, 0, 0))) return false;
        for (const auto& [dx, dy, dz] : {std::array{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}}) {
            const SectionPtr& section = neighbourhood.at(dx, dy, dz);
            if (!section || !section->isUniform() || !isOpaque(section->get(0, 0, 0))) return false;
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

    // 0 is fully lit, 3 is a corner between two opaque blocks.
    uint32_t cornerOcclusion(const PaddedBlocks& blocks, int index, const CornerSteps& steps) {
        const bool side1 = isOpaque(blocks[index + steps.side1]);
        const bool side2 = isOpaque(blocks[index + steps.side2]);
        if (side1 && side2) return 3;
        return side1 + side2 + isOpaque(blocks[index + steps.diagonal]);
    }

    // Light at a corner: the average of the places around it in front of the face. Opaque ones do not count.
    uint32_t cornerLight(const PaddedBlocks& blocks, const SectionLight& light, int front, int index, const CornerSteps& steps) {
        const bool side1 = !isOpaque(blocks[index + steps.side1]), side2 = !isOpaque(blocks[index + steps.side2]);
        const bool diagonal = (side1 || side2) && !isOpaque(blocks[index + steps.diagonal]);
        uint32_t sky = light[front] >> 4, lamps = light[front] & 15, count = 1;
        const auto add = [&](int place) {
            sky += light[place] >> 4;
            lamps += light[place] & 15;
            count++;
        };
        if (side1) add(index + steps.side1);
        if (side2) add(index + steps.side2);
        if (diagonal) add(index + steps.diagonal);
        return (sky + count / 2) / count << 4 | (lamps + count / 2) / count;
    }

    // How many quarters of a block the surface of the water lies lower at one of the upper corners of a block. All
    // four blocks around the corner come to the same answer, so the slope has no gaps.
    uint32_t waterDrop(const PaddedBlocks& blocks, int index, glm::ivec3 corner) {
        const int alongX = PaddedBlocks::step({corner.x * 2 - 1, 0, 0}), alongZ = PaddedBlocks::step({0, 0, corner.z * 2 - 1}), up = PaddedBlocks::step({0, 1, 0});
        int levels = 0, count = 0;
        for (int place : {index, index + alongX, index + alongZ, index + alongX + alongZ}) {
            if (!isWater(blocks[place])) continue;
            if (isWater(blocks[place + up])) return 0;
            levels += waterLevel(blocks[place]);
            count++;
        }
        const float height = static_cast<float>(levels) / static_cast<float>(count * STILL_WATER);
        return static_cast<uint32_t>(std::min(3.0f, (1.0f - height) * 4.0f + 0.5f));
    }

    // Walks through every group of connected see-through blocks and notes which sides it touches.
    SectionExits findExits(const Section& section) {
        if (section.isUniform()) return isOpaque(section.get(0, 0, 0)) ? SectionExits{} : OPEN_SECTION;
        Section::Blocks blocks;
        section.copyTo(blocks);
        std::array<bool, Section::VOLUME> isDone;
        for (int i = 0; i < Section::VOLUME; i++) isDone[i] = isOpaque(blocks[i]);
        std::array<uint16_t, Section::VOLUME> stack;
        SectionExits exits{};
        for (int start = 0; start < Section::VOLUME; start++) {
            if (isDone[start]) continue;
            uint8_t sides = 0;
            int size = 0;
            stack[size++] = static_cast<uint16_t>(start);
            isDone[start] = true;
            while (size > 0) {
                const int place = stack[--size];
                const int position[3] = {place & 15, place >> 8, place >> 4 & 15}; // x, y, z
                constexpr int STEPS[3] = {1, 256, 16};
                constexpr Direction LOWER[3] = {Direction::LEFT, Direction::DOWN, Direction::BACKWARD}, UPPER[3] = {Direction::RIGHT, Direction::UP, Direction::FORWARD};
                for (int axis = 0; axis < 3; axis++) {
                    for (int way : {-1, 1}) {
                        if (position[axis] == (way < 0 ? 0 : Section::SIZE - 1)) {
                            sides |= static_cast<uint8_t>(1 << static_cast<int>(way < 0 ? LOWER[axis] : UPPER[axis]));
                            continue;
                        }
                        const int next = place + way * STEPS[axis];
                        if (isDone[next]) continue;
                        isDone[next] = true;
                        stack[size++] = static_cast<uint16_t>(next);
                    }
                }
            }
            for (int side = 0; side < 6; side++) if (sides >> side & 1) exits[side] |= sides;
        }
        return exits;
    }

    // Plants: two crossed pictures. Each can be seen from both sides, but the graphics card leaves out
    // faces seen from behind, so there are two faces for each picture. Doors are one picture that lies flat at a side.
    void addPlants(const PaddedBlocks& blocks, const SectionLight& light, std::vector<Face>& faces) {
        for (int direction : {FIRST_CROSS_DIRECTION, FIRST_CROSS_DIRECTION + 1}) {
            for (int y = 0; y < Section::SIZE; y++) for (int z = 0; z < Section::SIZE; z++) for (int x = 0; x < Section::SIZE; x++) {
                const BlockInfo& info = infoOf(blocks[PaddedBlocks::index(x, y, z)]);
                const bool isPanel = info.shape == BlockShape::PANEL;
                if (info.shape != BlockShape::CROSS && !(isPanel && direction == FIRST_CROSS_DIRECTION)) continue;
                uint32_t panel = 0;
                if (isPanel) {
                    // An open door has turned by a quarter to the other side of its hinge.
                    const int form = doorForm(blocks[PaddedBlocks::index(x, y, z)]);
                    const bool isAlongZ = ((form & DoorForm::ALONG_Z) != 0) != ((form & DoorForm::OPEN) != 0);
                    panel = panelAt(isAlongZ ? Direction::LEFT : Direction::BACKWARD);
                }
                Face face = packFace(x, y, z, static_cast<Direction>(direction), panel, static_cast<uint32_t>(info.side), (light[PaddedBlocks::index(x, y, z)] | info.light) * 0x01010101u);
                faces.push_back(face);
                face.shape |= FACE_FROM_BEHIND;
                faces.push_back(face);
            }
        }
    }

}

SectionMesh meshSection(const SectionNeighbourhood& neighbourhood) {

    SectionMesh mesh;
    mesh.exits = findExits(*neighbourhood.at(0, 0, 0));
    if (hasNoFaces(neighbourhood)) return mesh;
    const PaddedBlocks blocks(neighbourhood);
    const SectionLight light(neighbourhood);

    for (int direction = 0; direction < 6; direction++) {
        const FaceSteps& steps = FACE_STEPS[direction];
        for (int y = 0; y < Section::SIZE; y++) {
            for (int z = 0; z < Section::SIZE; z++) {
                for (int x = 0; x < Section::SIZE; x++) {

                    const int index = PaddedBlocks::index(x, y, z);
                    const Block block = blocks[index];
                    if (block == Block::AIR) continue;
                    // Everything is visible through what is not opaque. Between two blocks of glass or water
                    // there is nothing to see, though.
                    const Block inFront = blocks[index + steps.normal];
                    if (isOpaque(inFront) || ((inFront == block || (isWater(inFront) && isWater(block))) && !isOpaque(block))) continue;
                    if (infoOf(block).shape == BlockShape::CROSS || infoOf(block).shape == BlockShape::PANEL) continue; // added at the end

                    uint32_t occlusion = 0, corners = 0;
                    for (int corner = 0; corner < 4; corner++) {
                        occlusion |= cornerOcclusion(blocks, index, steps.corners[corner]) << (corner * 2);
                        corners |= cornerLight(blocks, light, index + steps.normal, index, steps.corners[corner]) << (corner * 8);
                    }
                    if (infoOf(block).light > 0) corners |= 0x0F0F0F0F; // shines itself
                    const Direction side = static_cast<Direction>(direction);
                    if (!isWater(block)) {
                        mesh.opaque.push_back(packFace(x, y, z, side, occlusion, static_cast<uint32_t>(textureOf(block, side)), corners));
                        continue;
                    }
                    uint32_t drops = 0;
                    const bool isFull = side == Direction::DOWN || isWater(blocks[index + PaddedBlocks::step({0, 1, 0})]);
                    if (!isFull) {
                        for (int corner = 0; corner < 4; corner++) if (FACE_CORNERS[direction][corner].y == 1) drops |= waterDrop(blocks, index, FACE_CORNERS[direction][corner]) << (corner * 2);
                    }
                    mesh.transparent.push_back(packFace(x, y, z, side, drops, static_cast<uint32_t>(Texture::water), corners));
                    if (isFull) mesh.transparent.back().shape |= FULL_WATER;

                }
            }
        }
    }
    addPlants(blocks, light, mesh.opaque);

    // The surface of water can be seen from below as well: as the bottom of the air on top of it. Those
    // faces point down, the last direction water has.
    const size_t surfaces = mesh.transparent.size();
    for (size_t i = 0; i < surfaces; i++) {
        const uint32_t shape = mesh.transparent[i].shape;
        const uint32_t y = shape >> 4 & 15;
        if ((shape >> 12 & 7) != static_cast<uint32_t>(Direction::UP)) continue;
        if (y == 15) continue; // would belong to the section above. The sea does not end there, see SEA_LEVEL.
        mesh.transparent.push_back(packFace(shape & 15, y + 1, shape >> 8 & 15, Direction::DOWN, 0, static_cast<uint32_t>(Texture::water), FULL_SKY_LIGHT));
        const Face& above = mesh.transparent[i];
        const auto corner = [&](int number) { return above.light >> (number * 8) & 0xFF; }; // the corners go round the other way
        const auto drop = [&](int number) { return above.shape >> (16 + number * 2) & 3; };
        mesh.transparent.back().shape |= (drop(3) | drop(2) << 2 | drop(1) << 4 | drop(0) << 6) << 16;
        mesh.transparent.back().light = corner(3) | corner(2) << 8 | corner(1) << 16 | corner(0) << 24;
    }
    return mesh;

}
