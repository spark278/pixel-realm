#include "core/benchmark.h"

#include <algorithm>
#include <format>

#include "core/log.h"
#include "core/profiler.h"

namespace px {

namespace {
constexpr float WARM_UP = 1.f;  // the first second is loading and the first chunks
constexpr float SPIKE_MS = 20.f;  // a real hitch, not just waiting for vsync
}  // namespace

bool Benchmark::frame(float time, float frameMs, const std::string& rendererName) {
    if (!active() || time <= WARM_UP) return false;
    frames_.push_back(frameMs);
    if (frameMs > SPIKE_MS) {
        std::string scopes;
        for (const Profiler::Entry& en : Profiler::entries())
            if (en.ms > 1.0) scopes += std::format(" {}={:.1f}", en.name, en.ms);
        Log::info("BENCH spike at {:.2f}s: {:.1f} ms (previous frame:{})", time, frameMs, scopes);
    }
    if (time <= seconds_ + WARM_UP) return false;

    std::vector<float> sorted = frames_;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    for (float f : sorted) sum += f;
    Log::info("BENCH [{}] frames {}  avg {:.2f} ms ({:.0f} FPS)  p50 {:.2f}  p99 {:.2f}  max {:.2f}", rendererName,
              sorted.size(), sum / sorted.size(), 1000.0 / (sum / sorted.size()), sorted[sorted.size() / 2],
              sorted[sorted.size() * 99 / 100], sorted.back());
    for (const Profiler::Entry& en : Profiler::entries()) Log::info("BENCH   {:<14} {:.3f} ms", en.name, en.avgMs);
    seconds_ = 0;
    return true;
}

}  // namespace px
