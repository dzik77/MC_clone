#include <WorldGeneration/MeshWorkers.hpp>
#include <WorldGeneration/ChunkMesher.hpp>

void MeshWorkers::start() {
    isRunning = true;
    for (int i = 0; i < THREAD_COUNT; i++) threads.emplace_back(&MeshWorkers::work, this);
}

void MeshWorkers::stop() {
    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        isRunning = false;
        jobs.clear();
    }
    jobsAvailable.notify_all();
    for (auto& thread : threads) thread.join();
    threads.clear();
}

void MeshWorkers::push(std::vector<MeshJob> newJobs) {
    std::lock_guard<std::mutex> lock(jobsMutex);
    for (auto& job : newJobs) jobs.push_back(std::move(job));
}

void MeshWorkers::pushFirst(MeshJob job) {
    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        jobs.push_front(std::move(job));
    }
    jobsAvailable.notify_one();
}

std::optional<glm::ivec3> MeshWorkers::takeFinished() {
    std::lock_guard<std::mutex> lock(finishedMutex);
    if (finished.empty()) return std::nullopt;
    const glm::ivec3 position = finished.front();
    finished.pop_front();
    return position;
}

bool MeshWorkers::isIdle() {
    {
        std::lock_guard<std::mutex> lock(jobsMutex);
        if (!jobs.empty() || jobsInProgress > 0) return false;
    }
    std::lock_guard<std::mutex> lock(finishedMutex);
    return finished.empty();
}

void MeshWorkers::work() {

    while (true) {

        std::vector<MeshJob> batch;
        {
            std::unique_lock<std::mutex> lock(jobsMutex);
            jobsAvailable.wait(lock, [this] { return !jobs.empty() || !isRunning; });
            if (!isRunning) return;
            while (!jobs.empty() && batch.size() < JOBS_PER_BATCH) {
                batch.push_back(std::move(jobs.front()));
                jobs.pop_front();
            }
            jobsInProgress += static_cast<int>(batch.size());
        }

        for (const MeshJob& job : batch) {
            Chunk& section = job.chunkColumn->chunks[job.columnHeight];
            std::lock_guard<std::mutex> lock(section.meshMutex);
            // Jobs can finish out of order. Never replace a newer mesh with an older one.
            if (section.timeStamp > job.timestamp) continue;
            section.timeStamp = job.timestamp;
            generateMeshForChunkThreadSafe(job.chunkColumn, job.columnHeight, job.chunkColumn_Front, job.chunkColumn_Back, job.chunkColumn_Left, job.chunkColumn_Right);
            section.hasMeshToUpload = true;
        }

        // Block edits go to the front, so they are not stuck behind thousands of new sections
        // that the per-frame upload limit lets through only slowly.
        {
            std::lock_guard<std::mutex> lock(finishedMutex);
            for (const MeshJob& job : batch) {
                const glm::ivec3 position(job.chunkColumn->position.x, job.columnHeight, job.chunkColumn->position.y);
                if (job.priority) finished.push_front(position);
                else finished.push_back(position);
            }
        }
        const int batchSize = static_cast<int>(batch.size());
        batch.clear(); // lets go of the columns before the main thread may see "idle"
        {
            std::lock_guard<std::mutex> lock(jobsMutex);
            jobsInProgress -= batchSize;
        }
    }

}
