#include "core/file_watcher.h"

#include "core/files.h"
#include "core/log.h"

namespace px {

FileWatcher::FileWatcher(JobSystem& jobs) : jobs_(jobs) {}

FileWatcher::~FileWatcher() { jobs_.wait(checking_); }

void FileWatcher::watch(const std::string& group, const std::vector<std::string>& files, Callback onChange) {
    Group g;
    for (const std::string& f : files) g.files[f] = Files::modifiedTime(f);
    g.callback = std::move(onChange);
    std::lock_guard lock(mutex_);
    groups_[group] = std::move(g);
}

void FileWatcher::unwatch(const std::string& group) {
    std::lock_guard lock(mutex_);
    groups_.erase(group);
}

void FileWatcher::check() {
    // Copy the file list, stat without holding the lock, merge back.
    std::map<std::string, std::map<std::string, int64_t>> snapshot;
    {
        std::lock_guard lock(mutex_);
        for (auto& [name, g] : groups_) snapshot[name] = g.files;
    }
    for (auto& [name, files] : snapshot)
        for (auto& [file, time] : files) time = Files::modifiedTime(file);
    std::lock_guard lock(mutex_);
    for (auto& [name, files] : snapshot) {
        auto it = groups_.find(name);
        if (it == groups_.end()) continue;
        for (auto& [file, time] : files) {
            auto f = it->second.files.find(file);
            if (f == it->second.files.end() || f->second == time) continue;
            f->second = time;
            it->second.changed.push_back(file);
        }
    }
}

void FileWatcher::poll() {
    // Checks go on while disabled: changes keep piling up and are applied when re-enabled.
    auto now = std::chrono::steady_clock::now();
    if (checking_.done() && now - lastCheck_ >= interval) {
        lastCheck_ = now;
        jobs_.submit([this] { check(); }, &checking_);
    }
    if (!enabled) return;
    struct Fire {
        std::string group;
        Callback callback;
        std::vector<std::string> changed;
    };
    std::vector<Fire> fire;
    {
        std::lock_guard lock(mutex_);
        for (auto& [name, g] : groups_) {
            if (g.changed.empty()) continue;
            Log::info("Hot reload: {} ({} file(s), first: {})", name, g.changed.size(), g.changed.front());
            fire.push_back({name, g.callback, std::move(g.changed)});
            g.changed.clear();
        }
    }
    // Outside the lock: callbacks usually re-watch their group.
    for (auto& [group, cb, changed] : fire) {
        cb(changed);
        if (onChanged) onChanged(group, changed);
    }
}

}  // namespace px
