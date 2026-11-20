#include "gfx/pixel_ui.h"

#include <cmath>

namespace px {

namespace {
// Dark bronze theme, matching the game's ornate menus.
constexpr Color FILL{24, 17, 14, 225}, FILL_HOVER{44, 28, 18, 235}, BORDER{122, 86, 48, 255},
    BORDER_HOVER{236, 172, 72, 255}, DISABLED{110, 100, 92, 255};
}

bool PixelUi::hovered(Rect r) const {
    const Vec2& m = input_.mouseView;
    return input_.mouseInView && m.x >= r.x && m.x < r.x + r.w && m.y >= r.y && m.y < r.y + r.h;
}

namespace {
size_t codepoints(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}
}  // namespace

bool PixelUi::textField(Rect r, std::string_view text, std::string& value, bool& focused, size_t maxChars, float time) {
    if (input_.mouseClicked) focused = hovered(r);
    if (focused) {
        for (size_t i = 0; i < input_.typed.size(); ++i) {  // append, keeping whole UTF-8 characters
            unsigned char c = input_.typed[i];
            if ((c & 0xC0) != 0x80 && codepoints(value) >= maxChars) break;
            if (c >= 0x20) value += (char)c;
        }
        for (int i = 0; i < input_.backspaces && !value.empty(); ++i) {
            while (!value.empty() && ((unsigned char)value.back() & 0xC0) == 0x80) value.pop_back();
            if (!value.empty()) value.pop_back();
        }
        if (input_.enterPressed) focused = false;
    }
    bool hot = hovered(r) || focused;
    gfx_.panel(r, hot ? FILL_HOVER : FILL, focused ? BORDER_HOVER : BORDER);
    float ty = std::round(r.y + (r.h - gfx_.font.height()) / 2);
    gfx_.text(r.x + 8, ty, text);
    float vx = r.x + r.w - 6 - 140;
    gfx_.fillRect({vx - 4, r.y + 3, 144, r.h - 6}, {10, 7, 6, 255});
    gfx_.text(vx, ty, value, {255, 220, 140, 255});
    if (focused && std::fmod(time, 1.f) < 0.55f)  // blinking caret
        gfx_.fillRect({vx + gfx_.textWidth(value) + 1, ty - 1, 1, 10}, {255, 220, 140, 255});
    return focused;
}

void PixelUi::label(float x, float y, std::string_view text, Color c) { gfx_.text(x, y, text, c); }

void PixelUi::centered(Rect r, std::string_view text, Color c) {
    gfx_.text(std::round(r.x + (r.w - gfx_.textWidth(text)) / 2), std::round(r.y + (r.h - gfx_.font.height()) / 2), text, c);
}

bool PixelUi::button(Rect r, std::string_view text, bool enabled) {
    bool hot = enabled && hovered(r);
    gfx_.panel(r, hot ? FILL_HOVER : FILL, hot ? BORDER_HOVER : BORDER);
    centered(r, text, enabled ? WHITE : DISABLED);
    return hot && input_.mouseClicked;
}

int PixelUi::stepper(Rect r, std::string_view text, std::string_view value, bool enabled) {
    bool hot = enabled && hovered(r);
    gfx_.panel(r, hot ? FILL_HOVER : FILL, hot ? BORDER_HOVER : BORDER);
    Color c = enabled ? WHITE : DISABLED;
    float ty = std::round(r.y + (r.h - gfx_.font.height()) / 2);
    gfx_.text(r.x + 8, ty, text, c);

    // Value with arrows on the right; clicking the left/right half of that area steps.
    float vw = 120, vx = r.x + r.w - vw - 6;
    Rect left{vx, r.y, vw / 2, r.h}, right{vx + vw / 2, r.y, vw / 2, r.h};
    gfx_.text(vx, ty, "<", enabled && hovered(left) ? BORDER_HOVER : c);
    gfx_.text(vx + vw - gfx_.textWidth(">"), ty, ">", enabled && hovered(right) ? BORDER_HOVER : c);
    gfx_.text(std::round(vx + (vw - gfx_.textWidth(value)) / 2), ty, value, enabled ? Color{255, 220, 140, 255} : c);
    if (!enabled || !input_.mouseClicked) return 0;
    if (hovered(left)) return -1;
    if (hovered(right) || hovered(r)) return 1;  // clicking the row itself also advances
    return 0;
}

}  // namespace px
