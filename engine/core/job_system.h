#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace px {

// Counts the jobs submitted with it that have not finished yet; JobSystem::wait(group) waits for all of them.
// A group must outlive its jobs: owners wait for their group before they are destroyed.
class JobGroup {
public:
    JobGroup() = default;
    JobGroup(const JobGroup&) = delete;
    JobGroup& operator=(const JobGroup&) = delete;

    bool done() const { return pending_.load(std::memory_order_acquire) == 0; }
    int pending() const { return pending_.load(std::memory_order_acquire); }

private:
    friend class JobSystem;
    std::atomic<int> pending_{0};
};

// A pool of worker threads for background work: chunk generation, decoding images and sounds,
// hot reload checks. Jobs run in the order they were submitted, on any worker. No SDL.
//
// Waiting (wait, parallelFor) never just blocks: the waiting thread runs queued jobs itself until
// its group is done, so waiting inside a job is fine too. The destructor finishes every queued job.
// Jobs must not touch game state; results go back to the main thread through the owner's own queue
// (or EventBus::post). PROFILE in a job reaches only Tracy, where every job is a zone on its worker ("job N").
class JobSystem {
public:
    // workers: 0 = one per hardware thread, minus the main thread (at least 1).
    explicit JobSystem(int workers = 0);
    ~JobSystem();
    JobSystem(const JobSystem&) = delete;
    JobSystem& operator=(const JobSystem&) = delete;

    void submit(std::function<void()> job, JobGroup* group = nullptr);
    void wait(JobGroup& group);
    // fn(i) for i in [0, count), spread over the workers and the calling thread; returns when all are done.
    void parallelFor(int count, const std::function<void(int)>& fn);

    struct Stats {
        int workers = 0;
        int queued = 0;    // submitted, not started
        int running = 0;   // started, not finished
        uint64_t done = 0; // finished since start
    };
    Stats stats() const;
    int workers() const { return (int)threads_.size(); }

private:
    struct Job {
        std::function<void()> fn;
        JobGroup* group;
    };
    void workerLoop(int index);
    void run(Job& job);  // the lock is not held

    mutable std::mutex mutex_;
    std::condition_variable wake_;      // a job was queued, or stop
    std::condition_variable finished_;  // a job finished (for wait)
    std::deque<Job> queue_;
    int running_ = 0;
    uint64_t done_ = 0;
    bool stop_ = false;
    std::vector<std::string> names_;    // "job 1"...: thread names in Tracy
    std::vector<std::thread> threads_;  // last: started after everything they use exists
};

}  // namespace px
