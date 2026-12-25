#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <utility>

// Keeps track of which parts of a large buffer are in use. It only does the bookkeeping and never
// touches the buffer, so it works for any unit (here: faces) and can be tested without a GPU.
//
// Free ranges are sorted twice: by size, to find the smallest one that fits, and by offset, to find
// the neighbours to merge with when a range is given back.
class RangeAllocator {
    public:

        // Returns the offset, or nothing when no free range is large enough.
        std::optional<std::size_t> allocate(std::size_t size);
        void free(std::size_t offset, std::size_t size);

        // Adds free space at the end.
        void grow(std::size_t newCapacity);

        std::size_t getCapacity() const { return capacity; }
        std::size_t getUsed() const { return used; }

    private:

        void insertFree(std::size_t offset, std::size_t size);
        void eraseFree(std::map<std::size_t, std::size_t>::iterator range);

        std::map<std::size_t, std::size_t> sizeByOffset;
        std::set<std::pair<std::size_t, std::size_t>> bySize; // size, offset
        std::size_t capacity = 0;
        std::size_t used = 0;
};
