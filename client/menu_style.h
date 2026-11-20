#pragma once
#include <map>
#include <string>
#include <string_view>

#include "gfx/pixel_ui.h"
#include "platform/engine.h"

// The ornate look of every menu screen: bronze-framed slabs, gold lettering, ember glow on hover.
// Buttons and panels are PixelLab art (data/sprites/ui/menu_*.png) cut into nine: the corners stay
// as drawn, the edges and the middle repeat, so any size keeps the art's own pixels.
class MenuStyle {
public:
    static constexpr float BUTTON_H = 34;  // the height of the button art: buttons look best at it

    explicit MenuStyle(px::Engine& engine) : ui(engine.gfx, engine.input), engine_(engine) {}

    void panel(px::Rect r);
    // Returns true when clicked; `selected` lights it up like a hover (keyboard focus).
    bool button(px::Rect r, std::string_view label, bool selected = false, bool enabled = true);
    // A round arrow button (dir -1 left, +1 right) with its top left at (x, y); true when clicked.
    bool arrow(float x, float y, int dir, bool enabled = true);
    static constexpr float ARROW_W = 28, ARROW_H = 30;
    void goldText(float x, float y, std::string_view s, int scale);

    px::PixelUi ui;  // steppers and text fields

private:
    struct Slice {
        const char* file;  // under data/
        int left, top, right, bottom;
    };
    // The art of `s` at w x h, made once per size as a runtime sprite.
    const px::Sprite& sliced(const Slice& s, int w, int h);

    px::Engine& engine_;
    std::map<std::string, std::string> made_;  // "<file> <w>x<h>" -> runtime sprite id
};
