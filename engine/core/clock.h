#pragma once
#include <chrono>
#include <cstdint>
#include <random>

namespace px {

// Milliseconds of the wall clock: unique file names (screenshots...).
inline uint64_t wallClockMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

// A seed that differs on every call and every run (new worlds, random characters).
inline uint32_t randomSeed() {
    using namespace std::chrono;
    uint64_t t = (uint64_t)high_resolution_clock::now().time_since_epoch().count();
    return std::random_device{}() ^ (uint32_t)t ^ (uint32_t)(t >> 32);
}

}  // namespace px
