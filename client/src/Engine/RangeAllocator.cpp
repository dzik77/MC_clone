#include <Engine/RangeAllocator.hpp>

void RangeAllocator::insertFree(std::size_t offset, std::size_t size) {
    sizeByOffset.emplace(offset, size);
    bySize.emplace(size, offset);
}

void RangeAllocator::eraseFree(std::map<std::size_t, std::size_t>::iterator range) {
    bySize.erase({range->second, range->first});
    sizeByOffset.erase(range);
}

std::optional<std::size_t> RangeAllocator::allocate(std::size_t size) {
    auto smallestFit = bySize.lower_bound({size, 0});
    if (smallestFit == bySize.end()) return std::nullopt;
    const auto [freeSize, offset] = *smallestFit;
    eraseFree(sizeByOffset.find(offset));
    if (freeSize > size) insertFree(offset + size, freeSize - size);
    used += size;
    return offset;
}

void RangeAllocator::free(std::size_t offset, std::size_t size) {
    used -= size;
    auto right = sizeByOffset.lower_bound(offset);
    if (right != sizeByOffset.begin()) {
        auto left = std::prev(right);
        if (left->first + left->second == offset) {
            offset = left->first;
            size += left->second;
            eraseFree(left);
        }
    }
    if (right != sizeByOffset.end() && offset + size == right->first) {
        size += right->second;
        eraseFree(right);
    }
    insertFree(offset, size);
}

void RangeAllocator::grow(std::size_t newCapacity) {
    if (newCapacity <= capacity) return;
    const std::size_t added = newCapacity - capacity;
    const std::size_t offset = capacity;
    capacity = newCapacity;
    used += added; // free() takes it off again
    free(offset, added);
}
