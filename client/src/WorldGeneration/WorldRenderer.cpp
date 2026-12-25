#include <WorldGeneration/WorldRenderer.hpp>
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

    // Two passes (opaque, water) times two frames
    indirectCommandBufferSize = MAX_SECTIONS * sizeof(DrawElementsIndirectCommand) * 4;
    glCreateBuffers(1, &indirectCommandBuffer);
    glNamedBufferStorage(indirectCommandBuffer, indirectCommandBufferSize, nullptr, MAP_FLAGS);
    mappedIndirectCommands = static_cast<DrawElementsIndirectCommand*>(glMapNamedBufferRange(indirectCommandBuffer, 0, indirectCommandBufferSize, MAP_FLAGS));

    for (int i = MAX_SECTIONS - 1; i >= 0; i--) freePositionSlots.push_back(i);

}

void WorldRenderer::clean() {
    glDeleteBuffers(1, &faceBuffer);
    glDeleteBuffers(1, &indexBuffer);
    glDeleteBuffers(1, &positionBuffer);
    glDeleteBuffers(1, &indirectCommandBuffer);
    glDeleteVertexArrays(1, &vertexArray);
}

size_t WorldRenderer::getGpuBufferBytes() const {
    return faceAllocator.getCapacity() * sizeof(Face) + MAX_FACES_PER_SECTION * 6 * sizeof(uint16_t)
         + MAX_SECTIONS * sizeof(glm::vec4) + indirectCommandBufferSize;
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

void WorldRenderer::removeColumn(ChunkColumn& column) {
    for (const Chunk& section : column.chunks) freePositionSlots.push_back(section.positionSlot);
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
    if (faces.empty()) range.release();
    else glNamedBufferSubData(faceBuffer, range.offset * sizeof(Face), faces.size() * sizeof(Face), faces.data());
}

void WorldRenderer::uploadMesh(Chunk& section, const SectionMesh& mesh) {
    upload(section.opaque, mesh.opaque);
    upload(section.transparent, mesh.transparent);
    section.isMeshGenerated = true;
}

// ---------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------

void WorldRenderer::addCommand(const Chunk& section, const FaceRange& range) {
    if (range.count == 0) return;
    DrawElementsIndirectCommand command;
    command.count = range.count * 6;
    command.instanceCount = 1;
    command.firstIndex = 0;
    command.baseVertex = range.offset * 4; // the shader divides by four again to find the face
    command.baseInstance = section.positionSlot;
    commands.push_back(command);
}

void WorldRenderer::draw(int bufferSlot) {
    if (commands.empty()) return;
    const size_t first = static_cast<size_t>(bufferSlot) * MAX_SECTIONS;
    std::memcpy(mappedIndirectCommands + first, commands.data(), commands.size() * sizeof(DrawElementsIndirectCommand));

    glBindTextureUnit(0, textureArray);
    glBindVertexArray(vertexArray);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirectCommandBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(first * sizeof(DrawElementsIndirectCommand)),
                                static_cast<GLsizei>(commands.size()), 0);
}

void WorldRenderer::renderOpaque(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center) {

    commands.clear();
    for (const glm::ivec2& offset : offsets) {
        auto it = columns.find(center + offset);
        if (it == columns.end()) continue;
        for (const Chunk& section : it->second->chunks) addCommand(section, section.opaque);
    }

    currentBufferIndex = currentFrame % 2;
    currentFrame++;

    // This is also the state that anything drawn between the two passes (players) relies on.
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    draw(currentBufferIndex);

}

void WorldRenderer::renderTransparent(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center) {

    // Far to near, so that water behind water blends in the right order.
    commands.clear();
    for (auto offset = offsets.rbegin(); offset != offsets.rend(); ++offset) {
        auto it = columns.find(center + *offset);
        if (it == columns.end()) continue;
        for (const Chunk& section : it->second->chunks) addCommand(section, section.transparent);
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    draw(2 + currentBufferIndex);

    // glClear only clears the depth buffer while writing to it is allowed.
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

}
