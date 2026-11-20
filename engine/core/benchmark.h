#pragma once
#include <string>
#include <vector>

namespace px {

// --bench <seconds>: records frame times (after a warm-up second), logs hitches with the
// profiler scopes of the frame before, and prints a summary at the end.
class Benchmark {
public:
    void start(float seconds) { seconds_ = seconds; }
    bool active() const { return seconds_ > 0; }
    // Call once per frame. Returns true when the run is over and the summary is logged.
    bool frame(float time, float frameMs, const std::string& rendererName);

private:
    float seconds_ = 0;
    std::vector<float> frames_;
};

}  // namespace px
