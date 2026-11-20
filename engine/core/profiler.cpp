#include "core/profiler.h"

#include <cstring>
#include <thread>

namespace px {

namespace {
std::vector<Profiler::Entry> list;
// Scopes are only measured on the main thread (static init runs there); jobs on workers are skipped.
const std::thread::id mainThread = std::this_thread::get_id();
thread_local const char* threadName = nullptr;
thread_local bool threadNamed = false;  // the name reached Tracy
}

void Profiler::record(const char* name, double ms) {
    if (std::this_thread::get_id() != mainThread) return;
    for (Entry& e : list)
        if (e.name == name || std::strcmp(e.name, name) == 0) {
            e.ms += ms;
            return;
        }
    list.push_back({name, ms, ms});
}

void Profiler::endFrame() {
    for (Entry& e : list) {
        e.avgMs = e.avgMs * 0.95 + e.ms * 0.05;
        e.ms = 0;
    }
#ifdef TRACY_ENABLE
    if (tracyOn()) FrameMark;
#endif
}

const std::vector<Profiler::Entry>& Profiler::entries() { return list; }

bool Profiler::tracyBuilt() {
#ifdef TRACY_ENABLE
    return true;
#else
    return false;
#endif
}

// TRACY_MANUAL_LIFETIME: the client starts here, not before main. It is never shut down: worker threads keep
// their Tracy queues until they exit, so tearing the client down earlier would leave them dangling.
bool Profiler::startTracy() {
#ifdef TRACY_ENABLE
    if (tracyOn()) return true;
    tracy::StartupProfiler();
    tracyOn_.store(true, std::memory_order_release);
    if (!threadName && std::this_thread::get_id() == mainThread) threadName = "main";
    threadReady();
    return true;
#else
    return false;
#endif
}

bool Profiler::tracyConnected() {
#ifdef TRACY_ENABLE
    return tracyOn() && TracyIsConnected;
#else
    return false;
#endif
}

void Profiler::nameThread(const char* name) {
    threadName = name;
    threadNamed = false;
    threadReady();
}

void Profiler::threadReady() {
#ifdef TRACY_ENABLE
    if (threadNamed || !threadName || !tracyOn()) return;
    tracy::SetThreadName(threadName);
    threadNamed = true;
#endif
}

void Profiler::plot(const char* name, double value) {
#ifdef TRACY_ENABLE
    if (tracyOn()) TracyPlot(name, value);
#else
    (void)name, (void)value;
#endif
}

void Profiler::plotBytes(const char* name, double bytes) {
#ifdef TRACY_ENABLE
    if (!tracyOn()) return;
    // Configured on every call: cheap, and a plot is configured before its first value without bookkeeping.
    TracyPlotConfig(name, tracy::PlotFormatType::Memory, false, true, 0);
    TracyPlot(name, bytes);
#else
    (void)name, (void)bytes;
#endif
}

void Profiler::message(const std::string& text, bool error) {
#ifdef TRACY_ENABLE
    if (tracyOn()) TracyMessageC(text.data(), text.size(), error ? 0xff6060 : 0xc8c8c8);
#else
    (void)text, (void)error;
#endif
}

}  // namespace px
