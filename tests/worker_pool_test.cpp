// Nothing may be lost, near work comes first, and unwanted work never runs.
#include "check.hpp"
#include <WorkerPool.hpp>
#include <atomic>
#include <chrono>

namespace {
    void waitUntilIdle(WorkerPool& pool) {
        while (!pool.isIdle()) std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
}

int main() {
    {
        WorkerPool pool(8);
        std::atomic<int> done = 0;
        for (int i = 0; i < 20000; i++) pool.submit({i % 100, i / 100}, [&done] { done++; });
        waitUntilIdle(pool);
        CHECK(done == 20000);
    }
    {
        // One thread, held back until everything is queued, so the order can be checked.
        WorkerPool pool(1);
        std::atomic<bool> mayStart = false;
        std::vector<int> order;
        pool.submitUrgent({0, 0}, [&] { while (!mayStart) std::this_thread::yield(); });
        for (int x : {5, 1, 9, 3, 7}) pool.submit({x, 0}, [&order, x] { order.push_back(x); });
        pool.submitUrgent({100, 0}, [&order] { order.push_back(100); });
        pool.setFocus({{8, 0}});
        pool.removeWhere([](glm::ivec2 column) { return column.x == 1; });
        mayStart = true;
        waitUntilIdle(pool);
        CHECK((order == std::vector<int>{100, 9, 7, 5, 3}));
    }
    {
        // Destroying a pool with waiting work must not hang.
        WorkerPool pool(2);
        for (int i = 0; i < 1000; i++) pool.submit({i, 0}, [] { std::this_thread::sleep_for(std::chrono::microseconds(100)); });
    }
    return testResult();
}
