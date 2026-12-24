// Allocations in GPU memory must never overlap, and freed memory must become usable again.
// OpenGL is not needed: GLAD's function pointers are replaced by functions that do nothing.
#include "check.hpp"
#include <Engine/VramAllocator.hpp>
#include <random>
#include <vector>

namespace {
    void APIENTRY fakeCreateBuffers(GLsizei, GLuint* buffers) { *buffers = 1; }
    void APIENTRY fakeNamedBufferStorage(GLuint, GLsizeiptr, const void*, GLbitfield) {}

    bool overlaps(size_t a, size_t aSize, size_t b, size_t bSize) { return a < b + bSize && b < a + aSize; }
}

int main() {
    glad_glCreateBuffers = fakeCreateBuffers;
    glad_glNamedBufferStorage = fakeNamedBufferStorage;

    constexpr size_t CAPACITY = 4'000'000;
    VramAllocator allocator;
    allocator.initialize(CAPACITY, CAPACITY);

    std::mt19937 random(7);
    std::vector<BufferAllocation> live;
    for (int i = 0; i < 20000; i++) {
        if (live.size() < 200 || (random() % 2 && live.size() < 400)) {
            live.push_back(allocator.allocate(random() % 4000 + 4, random() % 6000 + 6));
        } else {
            const size_t index = random() % live.size();
            allocator.free(live[index]);
            live[index] = live.back();
            live.pop_back();
        }
        if (i % 500 != 0) continue;
        for (size_t a = 0; a < live.size(); a++) {
            CHECK(live[a].vertexBlocks + live[a].vertexCount <= CAPACITY);
            CHECK(live[a].indexBlocks + live[a].indexCount <= CAPACITY);
            for (size_t b = a + 1; b < live.size(); b++) {
                CHECK(!overlaps(live[a].vertexBlocks, live[a].vertexCount, live[b].vertexBlocks, live[b].vertexCount));
                CHECK(!overlaps(live[a].indexBlocks, live[a].indexCount, live[b].indexBlocks, live[b].indexCount));
            }
        }
    }

    // With everything freed the free list must have merged back into one block.
    for (const auto& allocation : live) allocator.free(allocation);
    const BufferAllocation everything = allocator.allocate(CAPACITY - VERTEX_FAT_ALLOCATION, CAPACITY - INDEX_FAT_ALLOCATION);
    CHECK(everything.vertexBlocks == 0 && everything.vertexCount == CAPACITY);

    bool hasThrown = false;
    try { allocator.allocate(1, 1); } catch (const std::exception&) { hasThrown = true; }
    CHECK(hasThrown);
    return testResult();
}
