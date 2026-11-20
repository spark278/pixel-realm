#include "core/frame_loop.h"

#include <algorithm>

namespace px {

void FrameLoop::setTickRate(int ticksPerSecond) { step_ = 1.f / std::max(1, ticksPerSecond); }

void FrameLoop::beginFrame(float seconds) {
    dt_ = std::clamp(seconds, 0.f, maxFrame);
    time_ += dt_;
    accumulator_ += dt_;
}

bool FrameLoop::nextTick() {
    if (accumulator_ >= step_) {
        accumulator_ -= step_;
        return true;
    }
    alpha_ = accumulator_ / step_;
    return false;
}

}  // namespace px
