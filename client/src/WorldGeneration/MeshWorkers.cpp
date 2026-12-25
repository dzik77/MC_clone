#include <WorldGeneration/MeshWorkers.hpp>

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

std::optional<MeshResult> MeshWorkers::takeFinished() {
    std::lock_guard<std::mutex> lock(finishedMutex);
    if (finished.empty()) return std::nullopt;
    MeshResult result = std::move(finished.front());
    finished.pop_front();
    return result;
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

        std::vector<MeshResult> results;
        for (const MeshJob& job : batch) results.push_back({job.position, job.timestamp, meshSection(job.blocks)});

        // Block edits go to the front, so they are not stuck behind thousands of new sections
        // that the per-frame upload limit lets through only slowly.
        {
            std::lock_guard<std::mutex> lock(finishedMutex);
            for (size_t i = 0; i < batch.size(); i++) {
                if (batch[i].priority) finished.push_front(std::move(results[i]));
                else finished.push_back(std::move(results[i]));
            }
        }
        {
            std::lock_guard<std::mutex> lock(jobsMutex);
            jobsInProgress -= static_cast<int>(batch.size());
        }
    }

}
