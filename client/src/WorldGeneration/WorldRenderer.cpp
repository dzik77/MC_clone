#include <WorldGeneration/WorldRenderer.hpp>
#include <Engine/Frustum.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstring>
#include <stdexcept>

namespace {
    // Binding points of the storage buffers, the same numbers as in vertexWorld.glsl
    constexpr GLuint POSITION_BINDING = 0;
    constexpr GLuint FACE_BINDING = 1;
}

void WorldRenderer::initialize(GLuint textureArray) {

    this->textureArray = textureArray;
    growFaceBuffer();

    std::vector<uint16_t> indices;
    for (int face = 0; face < MAX_FACES_PER_SECTION; face++) {
        for (int corner : {0, 3, 2, 0, 2, 1}) indices.push_back(static_cast<uint16_t>(face * 4 + corner));
    }
    glCreateBuffers(1, &indexBuffer);
    glNamedBufferStorage(indexBuffer, indices.size() * sizeof(uint16_t), indices.data(), 0);
    glCreateVertexArrays(1, &vertexArray);
    glVertexArrayElementBuffer(vertexArray, indexBuffer);

    constexpr GLbitfield MAP_FLAGS = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    constexpr GLsizeiptr POSITION_BYTES = MAX_SECTIONS * sizeof(glm::vec4);
    glCreateBuffers(1, &positionBuffer);
    glNamedBufferStorage(positionBuffer, POSITION_BYTES, nullptr, MAP_FLAGS);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, POSITION_BINDING, positionBuffer);
    mappedPositions = static_cast<glm::vec4*>(glMapNamedBufferRange(positionBuffer, 0, POSITION_BYTES, MAP_FLAGS));

    for (int i = MAX_SECTIONS - 1; i >= 0; i--) freePositionSlots.push_back(i);

    glCreateTextures(GL_TEXTURE_2D_ARRAY, 1, &tintMap);
    glTextureStorage3D(tintMap, 1, GL_RGBA8, TINT_MAP_SIZE, TINT_MAP_SIZE, 3);
    glTextureParameteri(tintMap, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(tintMap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTextureParameteri(tintMap, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTextureParameteri(tintMap, GL_TEXTURE_WRAP_T, GL_REPEAT);

}

void WorldRenderer::clean() {
    glDeleteTextures(1, &tintMap);
    glDeleteBuffers(1, &faceBuffer);
    glDeleteBuffers(1, &indexBuffer);
    glDeleteBuffers(1, &positionBuffer);
    for (Frame& frame : frames) {
        glDeleteBuffers(1, &frame.commandBuffer);
        glDeleteSync(frame.fence);
    }
    glDeleteVertexArrays(1, &vertexArray);
}

size_t WorldRenderer::getGpuBufferBytes() const {
    size_t bytes = faceAllocator.getCapacity() * sizeof(Face) + MAX_FACES_PER_SECTION * 6 * sizeof(uint16_t) + MAX_SECTIONS * sizeof(glm::vec4);
    for (const Frame& frame : frames) bytes += frame.commandCapacity * sizeof(DrawElementsIndirectCommand);
    return bytes;
}

void WorldRenderer::addColumn(ChunkColumn& column) {
    for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
        if (freePositionSlots.empty()) throw std::runtime_error("Not enough position slots! Increase MAX_SECTIONS.");
        Chunk& section = column.chunks[i];
        section.opaque.allocator = section.transparent.allocator = &faceAllocator;
        section.positionSlot = freePositionSlots.back();
        freePositionSlots.pop_back();
        mappedPositions[section.positionSlot] = glm::vec4(
            column.position.x * WorldConfig::CHUNK_SIZE, i * WorldConfig::CHUNK_SIZE, column.position.y * WorldConfig::CHUNK_SIZE, 0.0f);
    }
}

void WorldRenderer::setClimate(glm::ivec2 column, const ColumnClimate& climate) {
    std::vector<FarTerrain::Tile::Climate> points;
    for (int i = 0; i < ColumnClimate::POINTS * ColumnClimate::POINTS; i++) points.push_back({climate.temperature[i], climate.humidity[i], climate.biome[i]});
    setClimateArea(column * WorldConfig::CHUNK_SIZE, points);
}

void WorldRenderer::setClimateArea(glm::ivec2 corner, const std::vector<FarTerrain::Tile::Climate>& climate) {
    std::vector<std::array<uint8_t, 4>> pixels(3 * climate.size());
    for (size_t i = 0; i < climate.size(); i++) {
        const float temperature = climate[i].temperature / 255.0f, humidity = climate[i].humidity / 255.0f;
        const glm::vec3 colors[3] = {BiomeColor::grass(temperature, humidity, climate[i].biome), BiomeColor::foliage(temperature, humidity, climate[i].biome),
                                     BiomeColor::water(temperature, humidity, climate[i].biome)};
        for (int layer = 0; layer < 3; layer++) {
            const glm::vec3 color = colors[layer] * 255.0f;
            pixels[layer * climate.size() + i] = {static_cast<uint8_t>(color.r), static_cast<uint8_t>(color.g), static_cast<uint8_t>(color.b), 255};
        }
    }
    constexpr int SPACING = WorldConfig::CHUNK_SIZE / ColumnClimate::POINTS;
    const int width = static_cast<int>(std::lround(std::sqrt(static_cast<double>(climate.size()))));
    const glm::ivec2 pixel = glm::ivec2(corner.x >> 3, corner.y >> 3) & (TINT_MAP_SIZE - 1);
    static_assert(SPACING == 8);
    glTextureSubImage3D(tintMap, 0, pixel.x, pixel.y, 0, width, width, 3, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}

void WorldRenderer::removeColumn(ChunkColumn& column) {
    if (column.isComplete()) haveColumnsChanged = true;
    // The frame before this one was the last that could draw them.
    std::vector<int>& retired = frames[(currentFrame + FRAMES - 1) % FRAMES].retiredPositionSlots;
    for (const Chunk& section : column.chunks) retired.push_back(section.positionSlot);
}

// ---------------------------------------------------------------------------------------------
// Uploading
// ---------------------------------------------------------------------------------------------

// Storage of a fixed size cannot grow, so the faces move to a new buffer twice as large. The copy
// happens on the GPU, and every face keeps its offset.
void WorldRenderer::growFaceBuffer() {
    const size_t oldCapacity = faceAllocator.getCapacity();
    const size_t newCapacity = oldCapacity == 0 ? INITIAL_FACES : oldCapacity * 2;
    GLuint larger;
    glCreateBuffers(1, &larger);
    glNamedBufferStorage(larger, newCapacity * sizeof(Face), nullptr, GL_DYNAMIC_STORAGE_BIT);
    if (oldCapacity > 0) {
        glCopyNamedBufferSubData(faceBuffer, larger, 0, 0, oldCapacity * sizeof(Face));
        glDeleteBuffers(1, &faceBuffer);
    }
    faceBuffer = larger;
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, FACE_BINDING, faceBuffer);
    faceAllocator.grow(newCapacity);
}

void WorldRenderer::upload(FaceRange& range, const std::vector<Face>& faces) {
    if (faces.size() > range.capacity) {
        range.release();
        const size_t capacity = faces.size() + faces.size() / 8 + 16;
        std::optional<size_t> offset;
        while (!(offset = faceAllocator.allocate(capacity))) growFaceBuffer();
        range.offset = static_cast<uint32_t>(*offset);
        range.capacity = static_cast<uint32_t>(capacity);
    }
    range.count = static_cast<uint32_t>(faces.size());
    if (faces.empty()) return range.release();

    std::array<uint16_t, FACE_DIRECTIONS> perDirection{};
    for (const Face& face : faces) perDirection[(face.shape >> 12) & 7]++;
    for (int direction = 0; direction < FACE_DIRECTIONS; direction++) {
        range.directionStarts[direction + 1] = range.directionStarts[direction] + perDirection[direction];
    }
    // Ordered with the draw calls by the driver, so this needs no fence.
    glNamedBufferSubData(faceBuffer, range.offset * sizeof(Face), faces.size() * sizeof(Face), faces.data());
}

void WorldRenderer::uploadMesh(ChunkColumn& column, int height, const SectionMesh& mesh) {
    Chunk& section = column.chunks[height];
    upload(section.opaque, mesh.opaque);
    upload(section.transparent, mesh.transparent);
    if (!section.isMeshGenerated && ++column.meshedSections == WorldConfig::CHUNK_COLUMN_HEIGHT) haveColumnsChanged = true;
    section.isMeshGenerated = true;
    for (int in = 0; in < 6; in++) for (int out = 0; out < 6; out++) {
        uint32_t& passages = column.passages[in][out];
        const uint32_t changed = (passages & ~(1u << height)) | static_cast<uint32_t>(mesh.exits[in] >> out & 1) << height;
        if (changed != passages) haveExitsChanged = true;
        passages = changed;
    }
}

// ---------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------

namespace {

    constexpr uint32_t PLANTS = 0b11 << FIRST_CROSS_DIRECTION; // can be seen from everywhere

    // One bit per direction, set when a face of the box pointing there can be visible. A face can only be
    // seen from the side it points to. The faces nearest to the opposite end of the box decide.
    uint32_t findVisibleDirections(glm::vec3 lowest, glm::vec3 highest, glm::vec3 camera) {
        auto bit = [](Direction direction, bool isVisible) { return static_cast<uint32_t>(isVisible) << static_cast<int>(direction); };
        return bit(Direction::FORWARD, camera.z > lowest.z) | bit(Direction::BACKWARD, camera.z < highest.z)
             | bit(Direction::RIGHT, camera.x > lowest.x) | bit(Direction::LEFT, camera.x < highest.x)
             | bit(Direction::UP, camera.y > lowest.y) | bit(Direction::DOWN, camera.y < highest.y) | PLANTS;
    }
    constexpr uint32_t ALL_DIRECTIONS = 0b11111111;

}

void WorldRenderer::addCommands(Commands& commands, const Chunk& section, const FaceRange& range, uint32_t visibleDirections) {
    if (range.count == 0) return;
    for (int direction = 0; direction < FACE_DIRECTIONS; direction++) {
        if (!(visibleDirections >> direction & 1)) continue;
        // Visible directions next to each other in the buffer share a command.
        const uint32_t start = range.directionStarts[direction];
        while (direction < FACE_DIRECTIONS - 1 && (visibleDirections >> (direction + 1) & 1)) direction++;
        const uint32_t count = range.directionStarts[direction + 1] - start;
        if (count == 0) continue;
        DrawElementsIndirectCommand command;
        command.count = count * 6;
        command.instanceCount = 1;
        command.firstIndex = 0;
        command.baseVertex = (range.offset + start) * 4; // the shader divides by four again to find the face
        command.baseInstance = section.positionSlot;
        commands.push_back(command);
        facesDrawn += count;
    }
}

// Looks from the section of the camera into its neighbours and on from there, but only through sides that
// are connected by air, water or glass inside of each section, and only away from the camera. A straight
// line of sight never turns back, so whatever is not found this way is hidden behind rock.
//
// Because the way only leads outwards, a column depends on nothing but the two next to it that are nearer
// to the camera. One pass over the columns from the middle to the edge is enough, and all sections of a
// column are done together as the 32 bits of a number.
void WorldRenderer::findReachable(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center, glm::vec3 camera, bool isInsideRock) {

    const glm::ivec3 start = glm::floor(camera / static_cast<float>(WorldConfig::CHUNK_SIZE));
    const glm::ivec4 search(start, isInsideRock);
    if (search == lastSearch && center == lastSearchCenter && !haveExitsChanged) return;
    lastSearch = search;
    lastSearchCenter = center;
    haveExitsChanged = false;
    const auto searchStart = std::chrono::steady_clock::now();

    constexpr int RADIUS = WorldConfig::VIEW_RADIUS, WIDTH = 2 * RADIUS + 1, HEIGHT = WorldConfig::CHUNK_COLUMN_HEIGHT;
    static_assert(HEIGHT == 32);
    searchGrid.assign(WIDTH * WIDTH, nullptr);
    const glm::ivec2 from = glm::ivec2(start.x, start.z) - center + RADIUS;
    const bool canSearch = !isInsideRock && start.y >= 0 && start.y < HEIGHT && from.x >= 0 && from.x < WIDTH && from.y >= 0 && from.y < WIDTH;
    for (const glm::ivec2& offset : offsets) {
        auto it = columns.find(center + offset);
        if (it == columns.end()) continue;
        it->second->reachable = canSearch ? 0u : ~0u; // from inside rock or outside the world, everything is drawn
        searchGrid[(offset.y + RADIUS) * WIDTH + offset.x + RADIUS] = it->second.get();
    }
    if (!canSearch) return;

    constexpr int FORWARD = static_cast<int>(Direction::FORWARD), BACKWARD = static_cast<int>(Direction::BACKWARD), LEFT = static_cast<int>(Direction::LEFT),
                  RIGHT = static_cast<int>(Direction::RIGHT), UP = static_cast<int>(Direction::UP), DOWN = static_cast<int>(Direction::DOWN);
    const uint32_t camera1 = 1u << start.y, fromCameraUp = ~0u << start.y, fromCameraDown = ~fromCameraUp | camera1;
    // For each column and side, the sections that can be entered through it
    searchEntered.assign(WIDTH * WIDTH, {});

    const auto visit = [&](int x, int z) {
        ChunkColumn* column = searchGrid[z * WIDTH + x];
        if (!column) return;
        std::array<uint32_t, 6>& entered = searchEntered[z * WIDTH + x];
        const uint32_t here = x == from.x && z == from.y ? camera1 : 0u; // the camera sees every side of its own section
        const auto leaves = [&](int out) {
            uint32_t sections = here;
            for (int in = 0; in < 6; in++) sections |= entered[in] & column->passages[in][out];
            return sections;
        };
        // Up and down inside the column until nothing new is found
        uint32_t upwards = 0, downwards = 0;
        do {
            upwards = entered[DOWN];
            entered[DOWN] |= (leaves(UP) & fromCameraUp) << 1;
        } while (entered[DOWN] != upwards);
        do {
            downwards = entered[UP];
            entered[UP] |= (leaves(DOWN) & fromCameraDown) >> 1;
        } while (entered[UP] != downwards);

        column->reachable = here;
        for (uint32_t sections : entered) column->reachable |= sections;
        if (x >= from.x && x + 1 < WIDTH) searchEntered[z * WIDTH + x + 1][LEFT] = leaves(RIGHT);
        if (x <= from.x && x > 0) searchEntered[z * WIDTH + x - 1][RIGHT] = leaves(LEFT);
        if (z >= from.y && z + 1 < WIDTH) searchEntered[(z + 1) * WIDTH + x][BACKWARD] = leaves(FORWARD);
        if (z <= from.y && z > 0) searchEntered[(z - 1) * WIDTH + x][FORWARD] = leaves(BACKWARD);
    };
    const auto visitRow = [&](int z) {
        for (int x = from.x; x < WIDTH; x++) visit(x, z);
        for (int x = from.x - 1; x >= 0; x--) visit(x, z);
    };
    for (int z = from.y; z < WIDTH; z++) visitRow(z);
    for (int z = from.y - 1; z >= 0; z--) visitRow(z);
    longestSearch = std::max(longestSearch, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - searchStart).count());

}

void WorldRenderer::beginFrame(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center,
                               const glm::mat4& viewProjection, glm::vec3 cameraPosition) {

    // Normally the GPU finished this frame's memory long ago. If not, wait for it.
    Frame& frame = frames[currentFrame];
    if (frame.fence) {
        while (glClientWaitSync(frame.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 1'000'000'000) == GL_TIMEOUT_EXPIRED) {}
        glDeleteSync(frame.fence);
        frame.fence = nullptr;
    }
    freePositionSlots.insert(freePositionSlots.end(), frame.retiredPositionSlots.begin(), frame.retiredPositionSlots.end());
    frame.retiredPositionSlots.clear();

    constexpr float SIZE = WorldConfig::CHUNK_SIZE;
    const Frustum frustum(viewProjection);
    auto sectionCorner = [](glm::ivec2 column, int height) { return glm::vec3(column.x * SIZE, height * SIZE, column.y * SIZE); };

    // First whole columns, then the sections of those that are left.
    visibleColumns.clear();
    for (const glm::ivec2& offset : offsets) {
        const glm::ivec2 position = center + offset;
        const glm::vec3 lowest = sectionCorner(position, 0);
        if (isCullingEnabled && !frustum.mayContain(lowest, lowest + glm::vec3(SIZE, WorldConfig::MAX_HEIGHT, SIZE))) continue;
        auto it = columns.find(position);
        if (it == columns.end()) continue;
        uint32_t visibleSections = 0;
        for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
            const Chunk& section = it->second->chunks[height];
            if (section.opaque.count == 0 && section.transparent.count == 0) continue;
            if (isCullingEnabled && !(it->second->reachable >> height & 1)) continue;
            const glm::vec3 corner = sectionCorner(position, height);
            if (!isCullingEnabled || frustum.mayContain(corner, corner + SIZE)) visibleSections |= 1u << height;
        }
        if (visibleSections) visibleColumns.push_back({it->second.get(), visibleSections});
    }

    facesDrawn = 0;
    auto addColumn = [&](Commands& commands, const ChunkColumn& column, uint32_t visibleSections, FaceRange Chunk::* range) {
        for (int height = 0; height < WorldConfig::CHUNK_COLUMN_HEIGHT; height++) {
            if (!(visibleSections >> height & 1)) continue;
            const glm::vec3 corner = sectionCorner(column.position, height);
            const uint32_t directions = isCullingEnabled ? findVisibleDirections(corner, corner + SIZE, cameraPosition) : ALL_DIRECTIONS;
            addCommands(commands, column.chunks[height], column.chunks[height].*range, directions);
        }
    };
    opaqueCommands.clear();
    transparentCommands.clear();
    // Opaque from near to far, so that near blocks hide far ones before those are shaded.
    for (const auto& [column, sections] : visibleColumns) addColumn(opaqueCommands, *column, sections, &Chunk::opaque);
    // Water from far to near, so that water behind water blends in the right order.
    for (auto it = visibleColumns.rbegin(); it != visibleColumns.rend(); ++it) addColumn(transparentCommands, *it->first, it->second, &Chunk::transparent);

    const size_t commandCount = opaqueCommands.size() + transparentCommands.size();
    if (commandCount > frame.commandCapacity) {
        glDeleteBuffers(1, &frame.commandBuffer); // also ends the mapping
        frame.commandCapacity = std::max<size_t>(commandCount * 2, 4096);
        constexpr GLbitfield MAP_FLAGS = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        const GLsizeiptr bytes = frame.commandCapacity * sizeof(DrawElementsIndirectCommand);
        glCreateBuffers(1, &frame.commandBuffer);
        glNamedBufferStorage(frame.commandBuffer, bytes, nullptr, MAP_FLAGS);
        frame.mappedCommands = static_cast<DrawElementsIndirectCommand*>(glMapNamedBufferRange(frame.commandBuffer, 0, bytes, MAP_FLAGS));
    }
    if (frame.mappedCommands) {
        std::copy(opaqueCommands.begin(), opaqueCommands.end(), frame.mappedCommands);
        std::copy(transparentCommands.begin(), transparentCommands.end(), frame.mappedCommands + opaqueCommands.size());
    }

}

void WorldRenderer::draw(size_t first, size_t count) {
    if (count == 0) return;
    glBindTextureUnit(0, textureArray);
    glBindTextureUnit(1, tintMap);
    glBindVertexArray(vertexArray);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, frames[currentFrame].commandBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(first * sizeof(DrawElementsIndirectCommand)),
                                static_cast<GLsizei>(count), 0);
}

void WorldRenderer::renderOpaque() {
    // This is also the state that anything drawn between the two passes (players) relies on.
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    draw(0, opaqueCommands.size());
}

void WorldRenderer::renderTransparent() {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    draw(opaqueCommands.size(), transparentCommands.size());

    // glClear only clears the depth buffer while writing to it is allowed.
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void WorldRenderer::endFrame() {
    frames[currentFrame].fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    currentFrame = (currentFrame + 1) % FRAMES;
}
