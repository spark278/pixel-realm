#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/job_system.h"

namespace px {

// Hot reload: twice per second poll() hands a check of the modification times of data files to
// the job system (disk access can be slow); callbacks run on the main thread inside poll(), so they
// can safely touch game state. Files are grouped by name ("sprites", "scripts"...); re-watching a
// group replaces it.
class FileWatcher {
public:
    using Callback = std::function<void(const std::vector<std::string>& changed)>;

    explicit FileWatcher(JobSystem& jobs);
    ~FileWatcher();  // waits for a check still running
    FileWatcher(const FileWatcher&) = delete;
    FileWatcher& operator=(const FileWatcher&) = delete;

    void watch(const std::string& group, const std::vector<std::string>& files, Callback onChange);
    void unwatch(const std::string& group);
    void poll();  // main thread: starts the next check when due, runs callbacks for changes found so far
    // Called in poll() after a group's own callback (the engine turns it into a FilesChanged event).
    std::function<void(const std::string& group, const std::vector<std::string>& changed)> onChanged;
    bool enabled = true;  // main thread only
    std::chrono::milliseconds interval{500};

private:
    struct Group {
        std::map<std::string, int64_t> files;
        Callback callback;
        std::vector<std::string> changed;  // found by a check, not yet handled
    };
    void check();  // a job: stats every file and marks the changed ones

    JobSystem& jobs_;
    JobGroup checking_;
    std::chrono::steady_clock::time_point lastCheck_ = std::chrono::steady_clock::now();
    std::mutex mutex_;
    std::map<std::string, Group> groups_;
};

}  // namespace px
