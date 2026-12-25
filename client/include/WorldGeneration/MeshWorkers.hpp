#pragma once
#include <WorldGeneration/Chunk.hpp>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// One section to mesh, with the neighbours it needs. The shared pointers keep the columns alive
// while a worker reads them.
struct MeshJob {
    std::shared_ptr<ChunkColumn> chunkColumn;
    int columnHeight;
    std::shared_ptr<ChunkColumn> chunkColumn_Front;
    std::shared_ptr<ChunkColumn> chunkColumn_Back;
    std::shared_ptr<ChunkColumn> chunkColumn_Left;
    std::shared_ptr<ChunkColumn> chunkColumn_Right;
    int timestamp;
    bool priority; // block edits jump the upload queue too, not just the mesh queue
};

// Threads that build meshes. The main thread puts jobs in and takes finished section positions
// out; only the main thread may talk to OpenGL, so uploading stays there.
class MeshWorkers {
    public:

        ~MeshWorkers() { stop(); }

        void start();
        void stop();

        void push(std::vector<MeshJob> jobs);
        void pushFirst(MeshJob job); // before everything that is already waiting
        void wakeOne() { jobsAvailable.notify_one(); }

        // Position of a section (column x, height, column z) whose mesh waits for upload.
        std::optional<glm::ivec3> takeFinished();

        bool isIdle();

    private:

        static constexpr int THREAD_COUNT = 4;
        static constexpr int JOBS_PER_BATCH = 10;

        void work();

        std::vector<std::thread> threads;

        std::mutex jobsMutex; // protects the three members below
        std::deque<MeshJob> jobs;
        int jobsInProgress = 0; // taken from the queue, not yet handed to the finished queue
        bool isRunning = false;
        std::condition_variable jobsAvailable;

        std::mutex finishedMutex; // protects the member below
        std::deque<glm::ivec3> finished;
};
