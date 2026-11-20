#pragma once
#include <atomic>
#include <chrono>
#include <string>
#include <vector>

#include "tracy/Tracy.hpp"  // TRACY_ENABLE comes from CMake (ENGINE_TRACY); without it every Tracy macro is empty

namespace px {

// Frame profiler in two parts:
// - our own: PROFILE("name") measures the enclosing scope, the dev UI and the benchmark show a smoothed
//   time per name. Main thread only: scopes in jobs on other threads are ignored here.
// - Tracy (third_party/tracy, the viewer is tools/tracy/tracy-profiler.exe): the same PROFILE scopes as
//   nested zones on every thread, frames, counters (plot) and the log. Off until startTracy() (--tracy):
//   until then nothing listens on the network and a scope costs one atomic load more.
class Profiler {
public:
    struct Entry {
        const char* name;
        double ms = 0;      // accumulated this frame
        double avgMs = 0;   // smoothed
    };
    static void record(const char* name, double ms);  // ProfileScope does it; main thread only
    static void endFrame();  // also the frame mark in Tracy
    static const std::vector<Entry>& entries();  // the scopes seen so far, with smoothed times

    // Starts the Tracy client: it listens on port 8086 (TRACY_PORT changes it) on every network, so the
    // viewer can connect from this or another computer (a game on a phone). Data waits for the viewer.
    // False when the engine is built without Tracy. It runs until the process ends.
    static bool startTracy();
    static bool tracyBuilt();
    static bool tracyOn() { return tracyOn_.load(std::memory_order_relaxed); }
    static bool tracyConnected();  // a viewer is connected right now
    // The name of the calling thread in Tracy. Kept and sent once Tracy runs: a thread that started
    // before startTracy() calls nameThread() again (or threadReady()) from its own loop.
    static void nameThread(const char* name);
    static void threadReady();  // sends the kept name when Tracy started after nameThread()
    // A counter in Tracy (one value per frame is enough). `name` must stay alive (a literal).
    static void plot(const char* name, double value);
    static void plotBytes(const char* name, double bytes);  // shown as memory
    static void message(const std::string& text, bool error = false);

private:
    static inline std::atomic<bool> tracyOn_{false};
};

struct ProfileScope {
    const char* name;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ~ProfileScope() {
        Profiler::record(name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }
};

#define PROFILE_CONCAT2(a, b) a##b
#define PROFILE_CONCAT(a, b) PROFILE_CONCAT2(a, b)
// `name` must be a string literal. Our profiler and a Tracy zone.
#define PROFILE(name)                                                    \
    ::px::ProfileScope PROFILE_CONCAT(profileScope_, __LINE__){name};    \
    PROFILE_ZONE(name)
// Only a Tracy zone: for places our flat per-frame list does not need (every job, every pass).
#define PROFILE_ZONE(name) ZoneNamedN(PROFILE_CONCAT(tracyZone_, __LINE__), name, ::px::Profiler::tracyOn())

}  // namespace px
