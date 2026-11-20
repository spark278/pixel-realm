#pragma once
#include <string>
#include <string_view>

#include "gfx/graphics.h"
#include "platform/input.h"

namespace px {

// Minimal immediate-mode UI in view pixels for in-game menus (pause, settings, later
// dialogues and inventories). Call widgets every frame; they return true when clicked.
class PixelUi {
public:
    PixelUi(Graphics& gfx, const Input& input) : gfx_(gfx), input_(input) {}

    bool hovered(Rect r) const;
    bool button(Rect r, std::string_view label, bool enabled = true);
    // "Label        < value >" row: returns -1 / +1 when an arrow is clicked, 0 otherwise.
    int stepper(Rect r, std::string_view label, std::string_view value, bool enabled = true);
    // Single-line text field. Click to focus (`focused` is kept by the caller); typing, Backspace,
    // Enter or a click elsewhere ends editing. Returns true while it has focus.
    bool textField(Rect r, std::string_view label, std::string& value, bool& focused, size_t maxChars, float time);
    void label(float x, float y, std::string_view text, Color c = WHITE);
    void centered(Rect r, std::string_view text, Color c = WHITE);

private:
    Graphics& gfx_;
    const Input& input_;
};

}  // namespace px
