#include "menu_backdrop.h"

#include <algorithm>
#include <cmath>

#include "core/noise.h"

using namespace px;

namespace {
constexpr float BG_W = 336, BG_H = 192;  // size of the background art (game pixels)

// Horizontally tileable value noise, so the fog texture can scroll forever.
float tiledNoise(float x, float y, int period, uint32_t seed) {
    int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
    float fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx);
    fy = fy * fy * (3 - 2 * fy);
    auto h = [&](int ix, int iy) { return hashFloat(((ix % period) + period) % period, iy, seed); };
    float a = h(x0, y0), b = h(x0 + 1, y0), c = h(x0, y0 + 1), d = h(x0 + 1, y0 + 1);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}
}  // namespace

void MenuBackdrop::releaseTextures() {
    fog_.reset();
    vignette_.reset();
}

void MenuBackdrop::ensureTextures() {
    if (!fog_) {
        // Pixel-art fog: low resolution, three hard alpha steps, drawn with nearest filtering.
        const int W = 160, H = 40;
        std::vector<uint8_t> px(W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float n = 0, amp = 0.55f, norm = 0;
                for (int o = 0; o < 4; ++o) {
                    int period = 8 << o;
                    n += tiledNoise(x * period / (float)W, y * period / (float)W * 2, period, 31 + o) * amp;
                    norm += amp;
                    amp *= 0.5f;
                }
                n /= norm;
                float band = std::sin((y + 0.5f) / H * 3.14159f);  // thicker in the middle, fades at top/bottom
                float a = std::clamp((n - 0.35f) * 1.8f, 0.f, 1.f) * band;
                a = a > 0.6f ? 1.f : a > 0.35f ? 0.6f : a > 0.15f ? 0.3f : 0.f;
                uint8_t* p = &px[(y * W + x) * 4];
                p[0] = 170, p[1] = 182, p[2] = 205, p[3] = (uint8_t)(a * 255);
            }
        fog_ = engine_.gfx.createTexture(W, H, px.data());
    }
    if (!vignette_) {
        const int W = 64, H = 36;
        std::vector<uint8_t> px(W * H * 4);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                float dx = (x + 0.5f) / W * 2 - 1, dy = (y + 0.5f) / H * 2 - 1;
                float d = std::sqrt(dx * dx * 0.8f + dy * dy);
                float a = std::clamp((d - 0.55f) / 0.6f, 0.f, 1.f);
                uint8_t* p = &px[(y * W + x) * 4];
                p[0] = 4, p[1] = 2, p[2] = 6, p[3] = (uint8_t)(a * a * 235);
            }
        vignette_ = engine_.gfx.createTexture(W, H, px.data(), Filter::Linear);
    }
}

void MenuBackdrop::updateEmbers(float dt) {
    float viewW = (float)engine_.viewW(), viewH = (float)engine_.viewH(), time = engine_.time();
    emberSpawn_ += dt * 45.f;
    while (emberSpawn_ >= 1.f) {
        emberSpawn_ -= 1.f;
        emberRng_ = emberRng_ * 1664525u + 1013904223u;
        float r1 = (emberRng_ >> 8) / float(1 << 24);
        emberRng_ = emberRng_ * 1664525u + 1013904223u;
        float r2 = (emberRng_ >> 8) / float(1 << 24);
        Ember e;
        // Mostly from the lava on the right half, some everywhere.
        float x = r1 < 0.7f ? viewW * (0.35f + r2 * 0.5f) : viewW * r2;
        e.pos = {x, viewH + 4.f};
        e.vel = {(r2 - 0.5f) * 8.f, -(14.f + r1 * 26.f)};
        e.maxLife = e.life = 3.f + r2 * 4.f;
        e.seed = r1 * 100.f;
        e.size = r1 > 0.85f ? 2 : 1;
        e.color = r2 > 0.6f ? Color{255, 214, 120, 255} : r2 > 0.25f ? Color{255, 140, 50, 255} : Color{230, 80, 30, 255};
        embers_.push_back(e);
    }
    for (Ember& e : embers_) {
        e.life -= dt;
        e.pos = e.pos + Vec2{e.vel.x + std::sin(time * 1.7f + e.seed) * 6.f, e.vel.y} * dt;
    }
    std::erase_if(embers_, [](const Ember& e) { return e.life <= 0; });
}

void MenuBackdrop::drawLightMap() {
    engine_.gfx.fill(WHITE);
}

void MenuBackdrop::draw(const char* spriteId, const SceneGlow* glows, size_t glowCount, float shade, int extraScale, Vec2 focus,
                        Vec2 focusView) {
    ensureTextures();
    Graphics& gfx = engine_.gfx;
    float viewW = (float)engine_.viewW(), viewH = (float)engine_.viewH(), time = engine_.time();
    // The art covers the view at a whole-number scale (crisp square pixels); a slow drift makes it breathe.
    float scale = std::ceil(std::max(viewW / BG_W, viewH / BG_H)) + extraScale;
    float ox = (viewW - BG_W * scale) / 2, oy = (viewH - BG_H * scale) / 2;
    if (focus.x >= 0) {  // put a point of interest where the layout wants it, but never show past the art's edge
        ox = std::clamp(focusView.x - focus.x * scale, viewW - BG_W * scale + 8, -8.f);
        oy = std::clamp(focusView.y - focus.y * scale, viewH - BG_H * scale + 4, -4.f);
    }
    ox = std::round(ox + std::sin(time * 0.06f) * 6.f);
    oy = std::round(oy + std::sin(time * 0.045f) * 3.f);
    const Sprite& bg = engine_.assets.sprite(spriteId);
    gfx.spriteIn(bg, 0, {ox, oy, BG_W * scale, BG_H * scale});

    // Glowing lava, windows and moon: additive soft lights that pulse.
    const Texture& soft = engine_.renderer.softLight();
    for (size_t gi = 0; gi < glowCount; ++gi) {
        const SceneGlow& g = glows[gi];
        float k = g.pulse > 0 ? 0.55f + 0.25f * std::sin(time * g.pulse + g.x) + 0.12f * std::sin(time * g.pulse * 3.7f) : 0.35f;
        float rx = g.radius * scale, ry = rx * 0.55f;
        Rect dst{ox + g.x * scale - rx, oy + g.y * scale - ry, rx * 2, ry * 2};
        gfx.image(soft, dst, {g.color.r, g.color.g, g.color.b, (uint8_t)(std::clamp(k, 0.f, 1.f) * 150)});
    }

    // Two layers of fog drifting at different speeds over the valley.
    for (int layer = 0; layer < 2; ++layer) {
        // Whole-number sizes and positions keep the fog pixels square and aligned with the art.
        float fs = scale * (layer ? 3 : 2), fw = 160 * fs, fh = 40 * fs;
        float fy = std::round(viewH * (layer ? 0.40f : 0.60f));
        float shift = std::floor(std::fmod(time * (layer ? 7.f : 12.f), fw) / scale) * scale;
        Color tint{255, 255, 255, (uint8_t)(layer ? 70 : 100)};
        for (float fx = -shift; fx < viewW; fx += fw) gfx.image(fog_, {fx, fy, fw, fh}, tint);
    }

    // Embers (pixel sparks with a flicker and fade-out).
    for (const Ember& e : embers_) {
        float fade = std::min(1.f, e.life / 1.2f) * (0.7f + 0.3f * std::sin(time * 20.f + e.seed));
        Color c = e.color;
        c.a = (uint8_t)(255 * std::clamp(fade, 0.f, 1.f));
        gfx.fillRect({std::round(e.pos.x), std::round(e.pos.y), (float)e.size, (float)e.size}, c);
    }

    // Darken one side for the menu, then the vignette over everything.
    float w = viewW * std::abs(shade);
    float x0 = shade > 0 ? 0 : viewW, x1 = shade > 0 ? w : viewW - w;
    Vertex v[4] = {{{x0, 0}, 0.01f, 0.f, 0.02f, 0.78f, {}},
                   {{x1, 0}, 0.01f, 0.f, 0.02f, 0.f, {}},
                   {{x1, viewH}, 0.01f, 0.f, 0.02f, 0.f, {}},
                   {{x0, viewH}, 0.01f, 0.f, 0.02f, 0.78f, {}}};
    int idx[6] = {0, 1, 2, 0, 2, 3};
    gfx.geometry(v, 4, idx, 6);
    gfx.image(vignette_);
}
