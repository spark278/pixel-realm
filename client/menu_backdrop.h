#pragma once
#include <cstdint>
#include <vector>

#include "platform/engine.h"

// A glowing spot of a menu backdrop (lava, windows, a campfire), in the art's own pixels.
struct SceneGlow {
    float x, y, radius;
    px::Color color;
    float pulse;  // 0 = steady
};

// Shared animated backdrop of the menu screens (main menu, character creator): art at a
// whole-number scale with a slow drift, pulsing glows, pixel fog, rising embers, a dark band
// for the menu and a vignette. The fog and vignette textures are made on first use.
class MenuBackdrop {
public:
    explicit MenuBackdrop(px::Engine& engine) : engine_(engine) {}

    // `shade`: share of the width darkened for the menu (> 0 on the left, < 0 on the right).
    // `extraScale` is added to the whole-number cover scale; `focus` (art pixel) is placed at `focusView` when given.
    void draw(const char* spriteId, const SceneGlow* glows, size_t glowCount, float shade, int extraScale = 0,
              px::Vec2 focus = {-1, -1}, px::Vec2 focusView = {});
    // The art is already lit: a white light map leaves it as it is.
    void drawLightMap();
    // Embers rise from the lava (or the campfire), sway and burn out.
    void updateEmbers(float dt);
    void clearEmbers() { embers_.clear(); }
    void releaseTextures();

private:
    struct Ember {
        px::Vec2 pos, vel;
        float life = 0, maxLife = 0, seed = 0;
        int size = 1;
        px::Color color{};
    };
    void ensureTextures();

    px::Engine& engine_;
    std::vector<Ember> embers_;
    float emberSpawn_ = 0;
    uint32_t emberRng_ = 12345;
    px::Texture fog_, vignette_;
};
