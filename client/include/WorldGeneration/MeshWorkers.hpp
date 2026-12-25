#pragma once
#include <WorldGeneration/ChunkMesher.hpp>
#include <glm/glm.hpp>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// One section to mesh. Sections never change, so the job is a snapshot: an edit that happens while
// it waits creates a new job and does not disturb this one.
struct MeshJob {
    glm::ivec3 position; // column x, height, column z
    SectionNeighbourhood blocks;
    int timestamp;
    bool priority; // block edits jump the upload queue too, not just the mesh queue
};

struct MeshResult {
    glm::ivec3 position;
    int timestamp;
    SectionMesh mesh;
};

// Threads that build meshes. The main thread puts jobs in and takes results out; only the main
// thread may talk to OpenGL, so uploading stays there.
class MeshWorkers {
    public:

        ~MeshWorkers() { stop(); }

        void start();
        void stop();

        void push(std::vector<MeshJob> jobs);
        void pushFirst(MeshJob job); // before everything that is already waiting
        void wakeOne() { jobsAvailable.notify_one(); }

        std::optional<MeshResult> takeFinished();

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
        std::deque<MeshResult> finished;
};
