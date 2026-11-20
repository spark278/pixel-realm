#include "core/job_system.h"

#include <algorithm>
#include <exception>

#include "core/log.h"
#include "core/profiler.h"

namespace px {

JobSystem::JobSystem(int workers) {
    if (workers <= 0) workers = std::max(1, (int)std::thread::hardware_concurrency() - 1);
    for (int i = 0; i < workers; ++i) names_.push_back("job " + std::to_string(i + 1));
    for (int i = 0; i < workers; ++i) threads_.emplace_back([this, i] { workerLoop(i); });
}

JobSystem::~JobSystem() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    for (std::thread& t : threads_) t.join();
}

void JobSystem::submit(std::function<void()> job, JobGroup* group) {
    if (group) group->pending_.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard lock(mutex_);
        queue_.push_back({std::move(job), group});
    }
    wake_.notify_one();
}

void JobSystem::run(Job& job) {
    PROFILE_ZONE("job");
    try {
        job.fn();
    } catch (const std::exception& e) {
        Log::error("Job failed: {}", e.what());
    } catch (...) {
        Log::error("Job failed");
    }
    // The group is touched last: once it reaches 0 its owner may destroy it.
    std::lock_guard lock(mutex_);
    --running_;
    ++done_;
    if (job.group) job.group->pending_.fetch_sub(1, std::memory_order_release);
    finished_.notify_all();
}

void JobSystem::workerLoop(int index) {
    Profiler::nameThread(names_[index].c_str());
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [&] { return stop_ || !queue_.empty(); });
        if (queue_.empty()) return;  // stop, and every queued job is done
        Job job = std::move(queue_.front());
        queue_.pop_front();
        ++running_;
        lock.unlock();
        Profiler::threadReady();  // Tracy may have started after this worker
        run(job);
        lock.lock();
    }
}

void JobSystem::wait(JobGroup& group) {
    std::unique_lock lock(mutex_);
    while (!group.done()) {
        if (!queue_.empty()) {
            // Help instead of blocking: the job we wait for may still be in the queue.
            Job job = std::move(queue_.front());
            queue_.pop_front();
            ++running_;
            lock.unlock();
            run(job);
            lock.lock();
        } else {
            finished_.wait(lock, [&] { return group.done() || !queue_.empty(); });
        }
    }
}

void JobSystem::parallelFor(int count, const std::function<void(int)>& fn) {
    if (count <= 0) return;
    std::atomic<int> next{0};
    auto drain = [&] {
        for (int i; (i = next.fetch_add(1, std::memory_order_relaxed)) < count;) fn(i);
    };
    JobGroup group;
    int helpers = std::min(count - 1, workers());
    for (int h = 0; h < helpers; ++h) submit(drain, &group);
    try {
        drain();
    } catch (...) {
        next = count;  // the helpers stop early; they use `group` and `next`, so wait for them anyway
        wait(group);
        throw;
    }
    wait(group);
}

JobSystem::Stats JobSystem::stats() const {
    std::lock_guard lock(mutex_);
    return {workers(), (int)queue_.size(), running_, done_};
}

}  // namespace px
