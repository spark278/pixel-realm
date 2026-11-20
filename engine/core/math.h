#pragma once
#include <cmath>
#include <cstdint>

namespace px {

// A point or a direction; in drawing code, view pixels.
struct Vec2 {
    float x = 0, y = 0;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    float length() const { return std::sqrt(x * x + y * y); }
    Vec2 normalized() const {
        float l = length();
        return l > 1e-6f ? Vec2{x / l, y / l} : Vec2{};
    }
};

struct Vec2i {
    int x = 0, y = 0;
    bool operator==(const Vec2i&) const = default;
};

// 8-bit RGBA colour.
struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool operator==(const Color&) const = default;
};

constexpr Color WHITE{255, 255, 255, 255};

// Rectangle with a float position and size (view pixels when drawing).
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(Vec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
};

// Division and remainder that round towards minus infinity (b > 0): floorDiv(-1, 16) == -1 and
// floorMod(-1, 16) == 15, so negative tile coordinates fall into the right chunk.
inline int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
inline int floorMod(int a, int b) { int m = a % b; return m < 0 ? m + b : m; }

}  // namespace px
