#include <WorldGeneration/WorldRenderer.hpp>
#include <Engine/Frustum.hpp>
#include <algorithm>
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
    constexpr int POINTS = ColumnClimate::POINTS;
    std::array<std::array<uint8_t, 4>, 3 * POINTS * POINTS> pixels;
    for (int i = 0; i < POINTS * POINTS; i++) {
        const float temperature = climate.temperature[i] / 255.0f, humidity = climate.humidity[i] / 255.0f;
        const glm::vec3 colors[3] = {BiomeColor::grass(temperature, humidity, climate.biome[i]), BiomeColor::foliage(temperature, humidity, climate.biome[i]),
                                     BiomeColor::water(temperature, humidity, climate.biome[i])};
        for (int layer = 0; layer < 3; layer++) {
            const glm::vec3 color = colors[layer] * 255.0f;
            pixels[layer * POINTS * POINTS + i] = {static_cast<uint8_t>(color.r), static_cast<uint8_t>(color.g), static_cast<uint8_t>(color.b), 255};
        }
    }
    const glm::ivec2 corner = (column * POINTS) & (TINT_MAP_SIZE - 1);
    glTextureSubImage3D(tintMap, 0, corner.x, corner.y, 0, POINTS, POINTS, 3, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}

void WorldRenderer::removeColumn(ChunkColumn& column) {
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

void WorldRenderer::uploadMesh(Chunk& section, const SectionMesh& mesh) {
    upload(section.opaque, mesh.opaque);
    upload(section.transparent, mesh.transparent);
    section.isMeshGenerated = true;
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
