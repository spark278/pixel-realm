#pragma once

namespace px {

// Frame timing with a fixed simulation step. Each frame:
//   loop.beginFrame(realSeconds);
//   while (loop.nextTick()) tick(loop.step());
// then render with loop.alpha() to interpolate between the last two ticks.
class FrameLoop {
public:
    explicit FrameLoop(int tickRate = 60) { setTickRate(tickRate); }
    void setTickRate(int ticksPerSecond);

    // `seconds` since the previous frame; long stalls (loading, a breakpoint) count as maxFrame.
    void beginFrame(float seconds);
    // True while one more fixed tick is due this frame (and consumes it).
    bool nextTick();

    float step() const { return step_; }
    float dt() const { return dt_; }               // this frame, seconds
    float frameMs() const { return dt_ * 1000.f; }
    float time() const { return time_; }           // seconds since start (sum of frames)
    float alpha() const { return alpha_; }         // 0..1: how far the frame is past the last tick
    float maxFrame = 0.25f;

private:
    float step_ = 1.f / 60, dt_ = 0, time_ = 0, accumulator_ = 0, alpha_ = 0;
};

}  // namespace px
