#include <WorldGeneration/WorldRenderer.hpp>
#include <cstring>
#include <stdexcept>

void WorldRenderer::initialize(GLuint textureArray) {

    this->textureArray = textureArray;
    vramAllocator.initialize(140'000'000, 250'000'000);

    glCreateVertexArrays(1, &globalVAO);
    glVertexArrayElementBuffer(globalVAO, vramAllocator.getIndexBufferID());
    glEnableVertexArrayAttrib(globalVAO, 0);
    glVertexArrayAttribIFormat(globalVAO, 0, 1, GL_UNSIGNED_INT, 0);
    glVertexArrayAttribBinding(globalVAO, 0, 0);
    glVertexArrayVertexBuffer(globalVAO, 0, vramAllocator.getVertexBufferID(), 0, sizeof(uint32_t));

    constexpr GLbitfield MAP_FLAGS = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    constexpr GLsizeiptr POSITION_BYTES = MAX_SECTIONS * sizeof(ChunkPosition);
    glCreateBuffers(1, &positionBuffer);
    glNamedBufferStorage(positionBuffer, POSITION_BYTES, nullptr, MAP_FLAGS);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, positionBuffer);
    mappedPositions = static_cast<ChunkPosition*>(glMapNamedBufferRange(positionBuffer, 0, POSITION_BYTES, MAP_FLAGS));

    // Two passes (opaque, water) times two frames
    indirectCommandBufferSize = MAX_SECTIONS * sizeof(DrawElementsIndirectCommand) * 4;
    glCreateBuffers(1, &indirectCommandBuffer);
    glNamedBufferStorage(indirectCommandBuffer, indirectCommandBufferSize, nullptr, MAP_FLAGS);
    mappedIndirectCommands = static_cast<DrawElementsIndirectCommand*>(glMapNamedBufferRange(indirectCommandBuffer, 0, indirectCommandBufferSize, MAP_FLAGS));

    for (int i = 0; i < MAX_SECTIONS; i++) freePositionSlots.push(i);

}

void WorldRenderer::clean() {
    for (GLsync& fence : fences) {
        glDeleteSync(fence); // ignores a fence that was never made
        fence = nullptr;
    }
    glDeleteBuffers(1, &positionBuffer);
    glDeleteBuffers(1, &indirectCommandBuffer);
    glDeleteVertexArrays(1, &globalVAO);
    vramAllocator.clean();
}

size_t WorldRenderer::getGpuBufferBytes() const {
    return vramAllocator.getTotalBytes() + MAX_SECTIONS * sizeof(ChunkPosition) + indirectCommandBufferSize;
}

void WorldRenderer::addColumn(ChunkColumn& column) {
    for (int i = 0; i < WorldConfig::CHUNK_COLUMN_HEIGHT; i++) {
        if (freePositionSlots.empty()) throw std::runtime_error("Not enough position slots! Increase MAX_SECTIONS.");
        column.chunks[i].ssboIndex = freePositionSlots.top();
        freePositionSlots.pop();
        mappedPositions[column.chunks[i].ssboIndex].position = glm::vec4(
            column.position.x * WorldConfig::CHUNK_SIZE, i * WorldConfig::CHUNK_SIZE, column.position.y * WorldConfig::CHUNK_SIZE, 0.0f);
    }
}

void WorldRenderer::removeColumn(ChunkColumn& column) {
    for (const Chunk& section : column.chunks) freePositionSlots.push(section.ssboIndex);
}

void WorldRenderer::uploadMesh(Chunk& section) {

    section.indiciesCountOpaque = section.indiciesOpaque.size();
    section.verticesCountOpaque = section.verticesOpaque.size();

    if (section.verticesCountOpaque > 0) {
        if (section.chunkAllocationOpaque.vertexCount < section.verticesOpaque.size() || section.chunkAllocationOpaque.indexCount < section.indiciesOpaque.size()){
            if (section.chunkAllocationOpaque.vertexBlocks > 0 && section.chunkAllocationOpaque.indexBlocks > 0){
                vramAllocator.free(section.chunkAllocationOpaque);
            }
            section.chunkAllocationOpaque = vramAllocator.allocate(section.verticesCountOpaque, section.indiciesCountOpaque);
        }
        glNamedBufferSubData(vramAllocator.getVertexBufferID(), section.chunkAllocationOpaque.vertexBlocks * sizeof(uint32_t), section.verticesCountOpaque * sizeof(uint32_t), section.verticesOpaque.data());
        glNamedBufferSubData(vramAllocator.getIndexBufferID(), section.chunkAllocationOpaque.indexBlocks * sizeof(uint16_t), section.indiciesCountOpaque * sizeof(uint16_t), section.indiciesOpaque.data());
    }

    section.indiciesCountTransparent = section.indiciesTransparent.size();
    section.verticesCountTransparent = section.verticesTransparent.size();

    if (section.verticesCountTransparent > 0) {
        if (section.chunkAllocationTransparent.vertexCount < section.verticesTransparent.size() || section.chunkAllocationTransparent.indexCount < section.indiciesTransparent.size()){
            if (section.chunkAllocationTransparent.vertexBlocks > 0 && section.chunkAllocationTransparent.indexBlocks > 0){
                vramAllocator.free(section.chunkAllocationTransparent);
            }
            section.chunkAllocationTransparent = vramAllocator.allocate(section.verticesCountTransparent, section.indiciesCountTransparent);
        }
        glNamedBufferSubData(vramAllocator.getVertexBufferID(), section.chunkAllocationTransparent.vertexBlocks * sizeof(uint32_t), section.verticesCountTransparent * sizeof(uint32_t), section.verticesTransparent.data());
        glNamedBufferSubData(vramAllocator.getIndexBufferID(), section.chunkAllocationTransparent.indexBlocks * sizeof(uint16_t), section.indiciesCountTransparent * sizeof(uint16_t), section.indiciesTransparent.data());
    }


    section.verticesOpaque.clear();
    section.indiciesOpaque.clear();
    section.verticesTransparent.clear();
    section.indiciesTransparent.clear();

    section.isMeshGenerated = true;
    section.hasMeshToUpload = false; // Reset the flag after uploading to GPU

}

void WorldRenderer::draw(const std::vector<DrawElementsIndirectCommand>& commands, int bufferSlot) {
    if (commands.empty()) return;
    const size_t first = static_cast<size_t>(bufferSlot) * MAX_SECTIONS;
    std::memcpy(mappedIndirectCommands + first, commands.data(), commands.size() * sizeof(DrawElementsIndirectCommand));

    glBindTextureUnit(0, textureArray);
    glBindVertexArray(globalVAO);
    glBindBuffer(GL_DRAW_INDIRECT_BUFFER, indirectCommandBuffer);
    glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, reinterpret_cast<void*>(first * sizeof(DrawElementsIndirectCommand)),
                                static_cast<GLsizei>(commands.size()), 0);
}

// Without this, the GPU can read a mix of two lists while the player moves. It then draws some columns twice,
// which shows as flickering water.
void WorldRenderer::waitForFence(int bufferIndex) {
    GLsync& fence = fences[bufferIndex];
    if (!fence) return;
    constexpr GLuint64 ONE_SECOND = 1'000'000'000; // in nanoseconds, then ask again
    while (glClientWaitSync(fence, GL_SYNC_FLUSH_COMMANDS_BIT, ONE_SECOND) == GL_TIMEOUT_EXPIRED) {}
    glDeleteSync(fence);
    fence = nullptr;
}

void WorldRenderer::renderOpaque(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center) {

    std::vector<DrawElementsIndirectCommand> commands;
    for (auto offset = offsets.begin(); offset != offsets.end(); ++offset) {
        auto it = columns.find(center + *offset);
        if (it == columns.end()) continue;
        for (const Chunk& section : it->second->chunks) {
            if (section.indiciesCountOpaque == 0 || !section.isMeshGenerated) continue;
            DrawElementsIndirectCommand command;
            command.count = section.indiciesCountOpaque;
            command.instanceCount = 1;
            command.firstIndex = section.chunkAllocationOpaque.indexBlocks;
            command.baseVertex = section.chunkAllocationOpaque.vertexBlocks;
            command.baseInstance = section.ssboIndex;
            commands.push_back(command);
        }
    }

    currentBufferIndex = currentFrame % 2;
    currentFrame++;
    waitForFence(currentBufferIndex);

    // This is also the state that anything drawn between the two passes (players) relies on.
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    draw(commands, currentBufferIndex);

}

void WorldRenderer::renderTransparent(const ColumnMap& columns, const std::vector<glm::ivec2>& offsets, glm::ivec2 center) {

    // Far to near, so that water behind water blends in the right order.
    std::vector<DrawElementsIndirectCommand> commands;
    for (auto offset = offsets.rbegin(); offset != offsets.rend(); ++offset) {
        auto it = columns.find(center + *offset);
        if (it == columns.end()) continue;
        for (const Chunk& section : it->second->chunks) {
            if (section.indiciesCountTransparent == 0 || !section.isMeshGenerated) continue;
            DrawElementsIndirectCommand command;
            command.count = section.indiciesCountTransparent;
            command.instanceCount = 1;
            command.firstIndex = section.chunkAllocationTransparent.indexBlocks;
            command.baseVertex = section.chunkAllocationTransparent.vertexBlocks;
            command.baseInstance = section.ssboIndex;
            commands.push_back(command);
        }
    }

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    draw(commands, 2 + currentBufferIndex);
    fences[currentBufferIndex] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

    // glClear only clears the depth buffer while writing to it is allowed.
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

}
