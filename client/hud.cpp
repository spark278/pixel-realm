#include "hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace px;

namespace {
constexpr float SLOT = 22, SLOT_GAP = 2;
constexpr float ROW_H = 28, PANEL_W = 236;
constexpr Color PANEL_FILL{24, 20, 32, 225}, PANEL_BORDER{120, 100, 70, 255};
}  // namespace

void Hud::bar(float x, float y, float w, float value, Color fill, const char* label) {
    gfx_.panel({x, y, w + 4, 12}, {20, 18, 28, 200}, {10, 8, 14, 255});
    gfx_.fillRect({x + 2, y + 2, std::round(w * std::clamp(value / 100.f, 0.f, 1.f)), 8}, fill);
    gfx_.text(x + w + 10, y + 2, label);
}

void Hud::icon(ItemId item, const Content& content, Rect dst, Color tint) {
    gfx_.spriteIn(assets_.sprite(content.item(item).icon), 0, dst, tint);
}

Rect Hud::craftingPanelRect(const Game& game, int viewW) const {
    return {viewW - PANEL_W - 8, 36, PANEL_W, 20 + ROW_H * game.content().recipes.size()};
}

int Hud::recipeAt(Vec2 view, const Game& game, int viewW) const {
    Rect p = craftingPanelRect(game, viewW);
    if (view.x < p.x || view.x >= p.x + p.w || view.y < p.y + 18) return -1;
    int row = (int)((view.y - p.y - 18) / ROW_H);
    return row < (int)game.content().recipes.size() ? row : -1;
}

int Hud::slotAt(Vec2 view, int viewW, int viewH) const {
    float hotbarW = HOTBAR_SIZE * (SLOT + SLOT_GAP) - SLOT_GAP;
    float hx = std::round((viewW - hotbarW) / 2), hy = viewH - SLOT - 6;
    if (view.y < hy - 4 || view.y >= hy + SLOT + 4 || view.x < hx) return -1;
    int i = (int)((view.x - hx) / (SLOT + SLOT_GAP));
    return i < HOTBAR_SIZE ? i : -1;
}

bool Hud::blocksMouse(Vec2 view, const Game& game, int viewW, int viewH, const HudState& state) const {
    if (state.craftingOpen) {
        Rect p = craftingPanelRect(game, viewW);
        if (view.x >= p.x && view.x < p.x + p.w && view.y >= p.y && view.y < p.y + p.h) return true;
    }
    float hotbarW = HOTBAR_SIZE * (SLOT + SLOT_GAP);
    return view.y >= viewH - SLOT - 6 && std::abs(view.x - viewW / 2.f) < hotbarW / 2;
}

void Hud::draw(Game& game, const HudState& state, const Input& input, int viewW, int viewH) {
    const Player& p = game.player();
    const Content& content = game.content();

    // Floating "+2 Деревина" texts rise and fade.
    for (const FloatingText& f : state.floating) {
        Color c = f.color;
        c.a = (uint8_t)(255 * std::clamp(1.f - f.age / 1.2f, 0.f, 1.f));
        gfx_.text(f.viewPos.x - gfx_.textWidth(f.text) / 2.f, f.viewPos.y - 60 - f.age * 18, f.text, c);
    }

    bar(8, 8, 80, p.health, {214, 64, 64, 255}, "Здоров'я");
    bar(8, 22, 80, p.hunger, {222, 150, 60, 255}, "Ситість");

    int minutes = (int)(game.timeOfDay() * 24 * 60);
    char clock[64];
    std::snprintf(clock, sizeof clock, "День %d  %02d:%02d", game.day(), minutes / 60, minutes % 60);
    // With touch controls the pause and help buttons take the corner.
    gfx_.text(viewW - gfx_.textWidth(clock) - (state.touchUi ? 64 : 8), 8, clock);

    // Hotbar
    float hotbarW = HOTBAR_SIZE * (SLOT + SLOT_GAP) - SLOT_GAP;
    float hx = std::round((viewW - hotbarW) / 2), hy = viewH - SLOT - 6;
    for (int i = 0; i < HOTBAR_SIZE; ++i) {
        float x = hx + i * (SLOT + SLOT_GAP);
        bool sel = i == p.selected;
        Color border = sel ? Color{255, 220, 90, 255} : Color{70, 64, 84, 255};
        gfx_.panel({x, hy, SLOT, SLOT}, {28, 24, 36, 210}, border);
        if (sel) gfx_.rect({x + 1, hy + 1, SLOT - 2, SLOT - 2}, border);
        const InventorySlot& s = p.slots[i];
        if (s.item == NONE) continue;
        icon(s.item, content, {x + 3, hy + 3, 16, 16});
        if (s.count > 1) {
            std::string n = std::to_string(s.count);
            gfx_.text(x + SLOT - gfx_.textWidth(n), hy + SLOT - 7, n);
        }
    }
    const InventorySlot& sel = p.slots[p.selected];
    std::string label = !state.hoverName.empty() ? state.hoverName : sel.item != NONE ? content.item(sel.item).name : "";
    if (!label.empty()) gfx_.text(std::round((viewW - gfx_.textWidth(label)) / 2.f), hy - 12, label, {230, 230, 210, 255});

    if (state.craftingOpen) {
        Rect pr = craftingPanelRect(game, viewW);
        gfx_.panel(pr, PANEL_FILL, PANEL_BORDER);
        gfx_.text(pr.x + 6, pr.y + 6, "Крафт", {255, 220, 140, 255});
        for (int i = 0; i < (int)content.recipes.size(); ++i) {
            const RecipeDef& rc = content.recipes[i];
            float y = pr.y + 18 + i * ROW_H;
            bool can = game.canCraft(i);
            if (i == state.hoveredRecipe) gfx_.panel({pr.x + 2, y, pr.w - 4, ROW_H - 2}, {60, 52, 70, 255}, {90, 80, 100, 255});
            uint8_t dim = can ? 255 : 110;
            icon(rc.result, content, {pr.x + 5, y + 5, 16, 16}, {dim, dim, dim, 255});
            std::string name = content.item(rc.result).name;
            if (rc.count > 1) name += " x" + std::to_string(rc.count);
            gfx_.text(pr.x + 26, y + 4, name, can ? WHITE : Color{140, 140, 140, 255});
            float cx = pr.x + 26;
            for (auto [item, n] : rc.cost) {
                bool enough = game.countItem(item) >= n;
                std::string txt = std::to_string(n);
                gfx_.text(cx, y + 16, txt, enough ? Color{150, 220, 140, 255} : Color{220, 110, 100, 255});
                cx += gfx_.textWidth(txt) + 1;
                icon(item, content, {cx, y + 13, 12, 12});
                cx += 18;
            }
        }
    }

    if (state.toastAge < 3.f && !state.toast.empty()) {
        uint8_t a = (uint8_t)(255 * std::clamp(3.f - state.toastAge, 0.f, 1.f));
        gfx_.text(std::round((viewW - gfx_.textWidth(state.toast)) / 2.f), 100, state.toast, {255, 240, 200, a});
    }

    if (state.showHelp && state.touchUi) {
        const char* lines[] = {
            "Рух: джойстик (палець у лівій половині екрана)",
            "Бити: кнопка «Бити» (найближче) або тримай палець на об'єкті",
            "Їсти / будувати: друга кнопка або дотик до вільної клітинки",
            "Комірки: дотик до панелі внизу   Зум: два пальці   ?: ця підказка",
        };
        float y = 40;
        for (const char* l : lines) {
            gfx_.text(8, y, l, {200, 200, 200, 230});
            y += 11;
        }
    } else if (state.showHelp) {
        std::string lines[] = {
            "Рух: " + input.describe("move_up") + "/" + input.describe("move_left") + "/" + input.describe("move_down") + "/" + input.describe("move_right"),
            "Добувати: " + input.describe("primary") + "   Їсти/будувати: " + input.describe("secondary"),
            "Крафт: " + input.describe("craft") + "   Зум: " + input.describe("zoom_in") + " " + input.describe("zoom_out") +
                "   Підказка: " + input.describe("help"),
            "Розробнику: " + input.describe("console") + " консоль (усі панелі), " + input.describe("editor") +
                " редактор",
        };
        float y = 40;
        for (const std::string& l : lines) {
            gfx_.text(8, y, l, {200, 200, 200, 230});
            y += 11;
        }
    }
}
