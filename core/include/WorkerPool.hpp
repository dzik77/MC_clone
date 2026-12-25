#pragma once
#include <glm/glm.hpp>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

// Background threads for work that belongs to a column: generating, compressing and meshing.
// The client and the server each have one pool.
//
// Work close to a player is done first. When players move, setFocus sorts the waiting work again, and
// removeWhere throws away what nobody needs any more. Urgent work (block edits) comes before all else.
class WorkerPool {
    public:

        explicit WorkerPool(int threadCount = defaultThreadCount());
        ~WorkerPool() { stop(); }
        // Drops the waiting work and returns when the running work is done.
        void stop();

        // Leaves two threads for the main thread and the rest of the system.
        static int defaultThreadCount();

        void submit(glm::ivec2 column, std::function<void()> work);
        // Not thrown away by removeWhere
        void submitKept(glm::ivec2 column, std::function<void()> work);
        void submitUrgent(glm::ivec2 column, std::function<void()> work);

        // The columns the players stand in.
        void setFocus(std::vector<glm::ivec2> columns);
        void removeWhere(const std::function<bool(glm::ivec2)>& isUnwanted);

        bool isIdle();

    private:

        struct Entry {
            int64_t priority; // squared distance to the nearest player, lowest first; urgent work is -1
            uint64_t sequence; // equal priorities run in the order they came in
            glm::ivec2 column;
            std::function<void()> work;
            bool isKept = false;
        };
        static bool comesLater(const Entry& a, const Entry& b);
        int64_t distanceToFocus(glm::ivec2 column) const;
        void push(Entry entry);
        void run();

        std::mutex mutex; // protects everything below except the threads
        std::condition_variable workAvailable;
        std::vector<Entry> heap;
        std::vector<glm::ivec2> focus;
        uint64_t nextSequence = 0;
        int workInProgress = 0;
        bool isStopping = false;

        std::vector<std::thread> threads;
};
