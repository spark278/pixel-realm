#pragma once
#include "core/math.h"

// Isometric projection of this game. World units are tiles; tile (i, j) covers [i, i+1) x [j, j+1).
// On screen a tile is a TILE_W x TILE_H diamond whose top vertex is at toScreen(i, j).
namespace iso {
constexpr int TILE_W = 64;  // in the hero's pixel size: the hero is about one tile wide and two tall
constexpr int TILE_H = 32;

inline px::Vec2 toScreen(float wx, float wy) {
    return {(wx - wy) * (TILE_W / 2.f), (wx + wy) * (TILE_H / 2.f)};
}

inline px::Vec2 toWorld(float sx, float sy) {
    float a = sx / (TILE_W / 2.f), b = sy / (TILE_H / 2.f);
    return {(a + b) * 0.5f, (b - a) * 0.5f};
}
}  // namespace iso
