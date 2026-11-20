#include "menu_style.h"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace px;

namespace {
constexpr Color GOLD_LIGHT{255, 228, 150, 255}, GOLD{236, 172, 72, 255}, GOLD_DARK{170, 92, 36, 255};
constexpr Color INK{10, 6, 5, 255};
}  // namespace

const Sprite& MenuStyle::sliced(const Slice& s, int w, int h) {
    std::string key = std::string(s.file) + " " + std::to_string(w) + "x" + std::to_string(h);
    auto it = made_.find(key);
    if (it != made_.end()) return engine_.assets.sprite(it->second);
    std::string id = "menu_sliced_" + std::to_string(made_.size());
    made_[key] = id;
    int sw = 0, sh = 0;
    std::vector<uint8_t> src;
    if (!engine_.assets.imagePixels(s.file, sw, sh, src)) return engine_.assets.sprite(id);  // the "missing" sprite
    // Each target pixel takes the source pixel of its band: corners and edges as they are, the
    // middle repeated (not stretched).
    auto map = [](int t, int size, int srcSize, int lo, int hi) {
        if (t < lo) return t;
        if (t >= size - hi) return srcSize - (size - t);
        int mid = std::max(1, srcSize - lo - hi);
        return lo + (t - lo) % mid;
    };
    int l = std::min(s.left, w / 2), r = std::min(s.right, w - l), t = std::min(s.top, h / 2), b = std::min(s.bottom, h - t);
    std::vector<uint8_t> out((size_t)w * h * 4);
    for (int y = 0; y < h; ++y) {
        int sy = map(y, h, sh, t, b);
        for (int x = 0; x < w; ++x) {
            int sx = map(x, w, sw, l, r);
            std::copy_n(&src[((size_t)sy * sw + sx) * 4], 4, &out[((size_t)y * w + x) * 4]);
        }
    }
    engine_.assets.setRuntimeSprite(id, w, h, std::move(out), 1, 0, 0);
    return engine_.assets.sprite(id);
}

void MenuStyle::panel(Rect r) {
    static constexpr Slice PANEL{"sprites/ui/menu_panel.png", 18, 18, 18, 18};
    engine_.gfx.spriteIn(sliced(PANEL, (int)r.w, (int)r.h), 0, r);
}

bool MenuStyle::button(Rect r, std::string_view label, bool selected, bool enabled) {
    static constexpr Slice NORMAL{"sprites/ui/menu_button.png", 16, 10, 16, 10};
    static constexpr Slice HOVER{"sprites/ui/menu_button_hover.png", 16, 10, 16, 10};
    static constexpr Slice DISABLED{"sprites/ui/menu_button_disabled.png", 16, 10, 16, 10};
    Graphics& gfx = engine_.gfx;
    bool hot = enabled && ui.hovered(r);
    bool lit = enabled && (hot || selected);
    gfx.spriteIn(sliced(!enabled ? DISABLED : lit ? HOVER : NORMAL, (int)r.w, (int)r.h), 0, r);
    Color text = !enabled ? Color{150, 140, 125, 255} : lit ? GOLD_LIGHT : Color{214, 196, 170, 255};
    float tw = (float)gfx.textWidth(label), tx = std::round(r.x + (r.w - tw) / 2), ty = std::round(r.y + (r.h - 8) / 2);
    gfx.text(tx, ty, label, text);
    if (lit) {
        // A flickering ember line under the label.
        uint8_t a = (uint8_t)(150 + 90 * std::sin(engine_.time() * 9.f));
        gfx.fillRect({tx - 2, ty + 10, tw + 4, 1}, {255, 140, 50, a});
    }
    return hot && engine_.input.mouseClicked;
}

bool MenuStyle::arrow(float x, float y, int dir, bool enabled) {
    Graphics& gfx = engine_.gfx;
    Rect r{std::round(x), std::round(y), ARROW_W, ARROW_H};
    bool hot = enabled && ui.hovered(r);
    if (hot) gfx.image(engine_.renderer.softLight(), {r.x - 10, r.y - 10, r.w + 20, r.h + 20}, {255, 150, 60, 110});
    uint8_t c = !enabled ? 120 : hot ? 255 : 225;
    gfx.spriteIn(engine_.assets.sprite(dir < 0 ? "menu_arrow_left" : "menu_arrow_right"), 0, r, {c, c, c, 255});
    return hot && engine_.input.mouseClicked;
}

void MenuStyle::goldText(float x, float y, std::string_view s, int scale) {
    Graphics& gfx = engine_.gfx;
    // Dark outline all around, a drop shadow, then three gold bands from light to dark.
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            if (dx || dy) gfx.font.draw(x + dx * std::max(1, scale / 2), y + dy * std::max(1, scale / 2), s, INK, scale);
    gfx.font.draw(x + scale, y + scale * 2, s, {0, 0, 0, 200}, scale);
    float h = 8.f * scale;
    const Color bands[3] = {GOLD_LIGHT, GOLD, GOLD_DARK};
    const float edges[4] = {0, std::round(h * 0.38f), std::round(h * 0.68f), h};
    for (int i = 0; i < 3; ++i) {
        gfx.setClip({0, y + edges[i], (float)engine_.viewW(), edges[i + 1] - edges[i]});
        gfx.font.draw(x, y, s, bands[i], scale);
    }
    // A glint sweeping across every few seconds.
    float w = (float)gfx.textWidth(s, scale), phase = std::fmod(engine_.time(), 5.f) / 1.2f;
    if (phase < 1.f) {
        gfx.setClip({x - 10 + (w + 20) * phase, y, (float)std::max(2, scale * 2), h});
        gfx.font.draw(x, y, s, {255, 250, 235, 230}, scale);
    }
    gfx.resetClip();
}
