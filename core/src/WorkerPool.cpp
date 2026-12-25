#include <WorkerPool.hpp>
#include <algorithm>
#include <limits>

int WorkerPool::defaultThreadCount() {
    return std::max(2, static_cast<int>(std::thread::hardware_concurrency()) - 2);
}

WorkerPool::WorkerPool(int threadCount) {
    for (int i = 0; i < threadCount; i++) threads.emplace_back(&WorkerPool::run, this);
}

void WorkerPool::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        isStopping = true;
        heap.clear();
    }
    workAvailable.notify_all();
    for (auto& thread : threads) thread.join();
    threads.clear();
}

// The standard heap functions keep the largest element at the front, so "larger" means "comes first".
bool WorkerPool::comesLater(const Entry& a, const Entry& b) {
    return a.priority != b.priority ? a.priority > b.priority : a.sequence > b.sequence;
}

int64_t WorkerPool::distanceToFocus(glm::ivec2 column) const {
    int64_t nearest = focus.empty() ? 0 : std::numeric_limits<int64_t>::max();
    for (const glm::ivec2& point : focus) {
        const int64_t dx = column.x - point.x, dz = column.y - point.y;
        nearest = std::min(nearest, dx * dx + dz * dz);
    }
    return nearest;
}

void WorkerPool::push(Entry entry) {
    entry.sequence = nextSequence++;
    heap.push_back(std::move(entry));
    std::push_heap(heap.begin(), heap.end(), comesLater);
}

void WorkerPool::submit(glm::ivec2 column, std::function<void()> work) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        push({distanceToFocus(column), 0, column, std::move(work)});
    }
    workAvailable.notify_one();
}

void WorkerPool::submitKept(glm::ivec2 column, std::function<void()> work) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        push({distanceToFocus(column), 0, column, std::move(work), true});
    }
    workAvailable.notify_one();
}

void WorkerPool::submitUrgent(glm::ivec2 column, std::function<void()> work) {
    {
        std::lock_guard<std::mutex> lock(mutex);
        push({-1, 0, column, std::move(work)});
    }
    workAvailable.notify_one();
}

void WorkerPool::setFocus(std::vector<glm::ivec2> columns) {
    std::lock_guard<std::mutex> lock(mutex);
    if (columns == focus) return;
    focus = std::move(columns);
    for (Entry& entry : heap) {
        if (entry.priority >= 0) entry.priority = distanceToFocus(entry.column);
    }
    std::make_heap(heap.begin(), heap.end(), comesLater);
}

void WorkerPool::removeWhere(const std::function<bool(glm::ivec2)>& isUnwanted) {
    std::lock_guard<std::mutex> lock(mutex);
    std::erase_if(heap, [&](const Entry& entry) { return !entry.isKept && isUnwanted(entry.column); });
    std::make_heap(heap.begin(), heap.end(), comesLater);
}

bool WorkerPool::isIdle() {
    std::lock_guard<std::mutex> lock(mutex);
    return heap.empty() && workInProgress == 0;
}

void WorkerPool::run() {
    std::unique_lock<std::mutex> lock(mutex);
    while (true) {
        workAvailable.wait(lock, [this] { return !heap.empty() || isStopping; });
        if (isStopping) return;
        std::pop_heap(heap.begin(), heap.end(), comesLater);
        {
            const std::function<void()> work = std::move(heap.back().work);
            heap.pop_back();
            workInProgress++;
            lock.unlock();
            work();
        } // whatever the work held on to is released here, outside the lock
        lock.lock();
        workInProgress--;
    }
}
