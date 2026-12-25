// Ranges must never overlap, and freed ranges must become usable again.
#include "check.hpp"
#include <Engine/RangeAllocator.hpp>
#include <map>
#include <random>
#include <vector>

int main() {
    RangeAllocator allocator;
    CHECK(!allocator.allocate(1));
    allocator.grow(100'000);

    struct Range { size_t offset, size; };
    std::mt19937 random(7);
    std::vector<Range> live;
    int timesGrown = 0;
    for (int i = 0; i < 20000; i++) {
        if (live.size() < 200 || (random() % 2 && live.size() < 400)) {
            const size_t size = random() % 4000 + 1;
            auto offset = allocator.allocate(size);
            if (!offset) {
                allocator.grow(allocator.getCapacity() * 2);
                timesGrown++;
                offset = allocator.allocate(size);
            }
            CHECK(offset.has_value());
            live.push_back({*offset, size});
        } else {
            const size_t index = random() % live.size();
            allocator.free(live[index].offset, live[index].size);
            live[index] = live.back();
            live.pop_back();
        }
        if (i % 100 != 0) continue;
        std::map<size_t, size_t> sorted;
        size_t total = 0;
        for (const Range& range : live) {
            CHECK(sorted.emplace(range.offset, range.size).second);
            total += range.size;
        }
        CHECK(total == allocator.getUsed());
        size_t end = 0;
        for (const auto& [offset, size] : sorted) {
            CHECK(offset >= end);
            end = offset + size;
        }
        CHECK(end <= allocator.getCapacity());
    }
    CHECK(timesGrown > 0);

    // With everything given back it must have merged into one range again, starting at 0.
    for (const Range& range : live) allocator.free(range.offset, range.size);
    CHECK(allocator.getUsed() == 0);
    CHECK(allocator.allocate(allocator.getCapacity()) == std::optional<size_t>(0));
    CHECK(!allocator.allocate(1));
    return testResult();
}
