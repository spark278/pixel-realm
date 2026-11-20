#pragma once
#include <string>
#include <vector>

#include "game.h"
#include "gfx/graphics.h"
#include "platform/input.h"

struct FloatingText {
    px::Vec2 worldPos;
    px::Vec2 viewPos;  // refreshed every frame from worldPos
    std::string text;
    px::Color color;
    float age = 0;
};

struct HudState {
    bool craftingOpen = false;
    bool showHelp = true;
    bool touchUi = false;  // touch controls are on screen: touch help, the clock moves away from their buttons
    int hoveredRecipe = -1;
    std::string hoverName;
    std::vector<FloatingText> floating;
    std::string toast;
    float toastAge = 99;
};

// Screen-space UI in view pixels: bars, clock, hotbar, crafting panel, messages.
class Hud {
public:
    Hud(px::Graphics& gfx, const px::Assets& assets) : gfx_(gfx), assets_(assets) {}

    void draw(Game& game, const HudState& state, const px::Input& input, int viewW, int viewH);
    int recipeAt(px::Vec2 view, const Game& game, int viewW) const;  // -1 if none
    int slotAt(px::Vec2 view, int viewW, int viewH) const;            // hotbar slot, -1 if none
    bool blocksMouse(px::Vec2 view, const Game& game, int viewW, int viewH, const HudState& state) const;

private:
    void bar(float x, float y, float w, float value, px::Color fill, const char* label);
    void icon(ItemId item, const Content& content, px::Rect dst, px::Color tint = px::WHITE);
    px::Rect craftingPanelRect(const Game& game, int viewW) const;

    px::Graphics& gfx_;
    const px::Assets& assets_;
};
