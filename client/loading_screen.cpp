// Loading screen in the spirit of the old dark fantasy games: a black screen, one item from the
// world lit by a dim glow above its gold name and a few lines of lore with a practical hint, and
// a small fire with "Завантаження" in the corner. Tips come from data/text/loading_tips.lua.
// Shown between the character creator and the new world.
#include <algorithm>
#include <cmath>
#include <utility>

#include "core/clock.h"
#include "core/log.h"
#include "game_app.h"
#include "script/lua_vm.h"

using namespace px;

namespace {
constexpr const char* TIPS_FILE = "text/loading_tips.lua";
constexpr float FADE = 0.6f;
constexpr Color TEXT{196, 184, 166, 255}, DIM{120, 108, 96, 255}, LINE{150, 104, 54, 255};

// tip{ icon = ..., title = ..., text = ... } calls collected into a table.
constexpr const char* PRELUDE = "__tips = {} function tip(t) __tips[#__tips + 1] = t end";

std::vector<GameApp::LoadingTip> loadTips() {
    std::vector<GameApp::LoadingTip> tips;
    LuaVM vm;
    if (!vm.runString(PRELUDE, "=tips prelude") || !vm.runFile(TIPS_FILE)) return tips;
    lua_State* L = vm.L();
    lua_getglobal(L, "__tips");
    int t = lua_gettop(L);
    for (int i = 1; i <= (int)lua_rawlen(L, t); ++i) {
        lua_rawgeti(L, t, i);
        int e = lua_gettop(L);
        GameApp::LoadingTip tip{lua::str(L, e, "icon"), lua::str(L, e, "title"), lua::str(L, e, "text")};
        if (!tip.text.empty()) tips.push_back(std::move(tip));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return tips;
}

// Splits `text` into lines no wider than `width` (paragraphs at "\n", an empty string between them).
std::vector<std::string> wrap(const Graphics& gfx, const std::string& text, float width) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string para = text.substr(start, end - start), line;
        size_t p = 0;
        while (p < para.size()) {
            size_t space = para.find(' ', p);
            if (space == std::string::npos) space = para.size();
            std::string word = para.substr(p, space - p);
            std::string next = line.empty() ? word : line + " " + word;
            if (!line.empty() && gfx.textWidth(next) > width) {
                lines.push_back(line);
                line = word;
            } else {
                line = next;
            }
            p = space + 1;
        }
        lines.push_back(line);
        if (end < text.size()) lines.emplace_back();
        start = end + 1;
    }
    return lines;
}
}  // namespace

class GameApp::LoadingScene : public Scene {
public:
    LoadingScene(GameApp& app, std::function<void()> work, std::function<void()> next, float minTime)
        : app_(app), gfx_(app.gfx), work_(std::move(work)), next_(std::move(next)), minTime_(minTime) {}
    const char* name() const override { return "loading"; }
    const char* inputContext() const override { return "menu"; }

    void onEnter() override;
    void update(float dt) override;
    void render() override { gfx_.fillRect({0, 0, (float)app_.viewW(), (float)app_.viewH()}, {0, 0, 0, 255}); }
    void renderLightMap(float) override { app_.backdrop_.drawLightMap(); }
    void renderUi() override;

private:
    struct Ember {
        Vec2 pos;
        float speed, life, maxLife, seed;
    };
    void drawTip(const LoadingTip& tip);
    void drawCornerFire();

    GameApp& app_;
    Graphics& gfx_;
    std::function<void()> work_, next_;
    float minTime_, time_ = 0, leaving_ = -1;  // leaving_: time of the fade out, -1 = not yet
    int frames_ = 0;
    const LoadingTip* tip_ = nullptr;
    std::vector<Ember> embers_;
    uint32_t rng_ = 777;
};

void GameApp::openLoading(std::function<void()> work, std::function<void()> next, float minTime) {
    scenes.clear();
    scenes.push<LoadingScene>(*this, std::move(work), std::move(next), minTime);
}

void GameApp::LoadingScene::onEnter() {
    // Read on every opening: edits to the tips show up without a restart.
    app_.tips_ = loadTips();
    auto& tips = app_.tips_;
    if (tips.empty()) return;
    int index = app_.args.has("--loading-tip") ? std::stoi(app_.args.value("--loading-tip")) : -1;
    if (index < 0) {
        // Random, but never the same tip twice in a row.
        index = (int)(randomSeed() % tips.size());
        if (index == app_.lastTip_ && tips.size() > 1) index = (index + 1) % (int)tips.size();
    }
    index = std::clamp(index, 0, (int)tips.size() - 1);
    app_.lastTip_ = index;
    tip_ = &tips[index];
}

void GameApp::LoadingScene::update(float dt) {
    time_ += dt;
    // The work runs once the first frames are on screen, so the tip shows while the game loads.
    if (++frames_ == 3 && work_) {
        work_();
        time_ = std::min(time_, 0.5f);  // a long load does not eat into the reading time
    }
    bool ready = frames_ > 3 && time_ >= minTime_;
    // Enter, Esc or a click skips the rest of the wait (but not the loading itself).
    bool skip = frames_ > 3 && time_ > FADE && (app_.input.pressed("menu_select") || app_.input.pressed("close") || app_.input.mouseClicked);
    if (leaving_ < 0 && (ready || skip)) leaving_ = time_;
    if (leaving_ >= 0 && time_ - leaving_ >= FADE) {
        auto next = std::move(next_);
        next_ = nullptr;
        if (next) next();
        return;
    }

    // Embers drift up from the bottom of the screen, like from a fire just out of sight.
    auto rnd = [this] {
        rng_ = rng_ * 1664525u + 1013904223u;
        return (rng_ >> 8) / 16777216.f;
    };
    float viewW = (float)app_.viewW(), viewH = (float)app_.viewH();
    if (embers_.size() < 26 && rnd() < dt * 9)
        embers_.push_back({{rnd() * viewW, viewH + 4}, 10 + rnd() * 16, 0, 5 + rnd() * 6, rnd() * 100});
    for (Ember& e : embers_) {
        e.life += dt;
        e.pos.y -= e.speed * dt;
        e.pos.x += std::sin(e.life * 1.3f + e.seed) * 6 * dt;
    }
    std::erase_if(embers_, [](const Ember& e) { return e.life >= e.maxLife; });
}

void GameApp::LoadingScene::renderUi() {
    // Fade in from black at the start, out to black at the end.
    float alpha = std::clamp(time_ / FADE, 0.f, 1.f);
    if (leaving_ >= 0) alpha = std::min(alpha, 1.f - std::clamp((time_ - leaving_) / FADE, 0.f, 1.f));

    for (const Ember& e : embers_) {
        float k = e.life / e.maxLife;
        gfx_.fillRect({std::round(e.pos.x), std::round(e.pos.y), 1, 1},
                      {255, (uint8_t)(120 + 60 * (1 - k)), 40, (uint8_t)(170 * std::sin(k * 3.14159f))});
    }
    if (tip_) drawTip(*tip_);
    drawCornerFire();
    // One black veil over everything does the fades.
    if (alpha < 1) gfx_.fillRect({0, 0, (float)app_.viewW(), (float)app_.viewH()}, {0, 0, 0, (uint8_t)(255 * (1 - alpha))});
}

void GameApp::LoadingScene::drawTip(const LoadingTip& tip) {
    float viewW = (float)app_.viewW(), viewH = (float)app_.viewH();
    const float textW = std::min(viewW - 48, 400.f);
    std::vector<std::string> lines = wrap(gfx_, tip.text, textW);
    const float lineH = 13, iconSize = 64;
    const Sprite* icon = tip.icon.empty() ? nullptr : app_.assets.find(tip.icon);
    // Everything is centred as one block a bit above the middle.
    float blockH = (icon ? iconSize + 18 : 0) + 16 + 16 + lines.size() * lineH;
    float y = std::round(std::max(16.f, (viewH - blockH) / 2 - 10));
    float cx = std::round(viewW / 2);

    if (icon) {
        // The item floats slowly in a dim warm light.
        float bob = std::round(std::sin(time_ * 1.6f) * 2);
        float glow = 0.75f + 0.25f * std::sin(time_ * 2.3f);
        gfx_.image(app_.engine.renderer.softLight(), {cx - 70, y - 30, 140, 124}, {255, 120, 50, (uint8_t)(80 * glow)});
        int scale = std::max(1, (int)iconSize / std::max(icon->w, icon->h));
        float w = (float)icon->w * scale, h = (float)icon->h * scale;
        gfx_.spriteIn(*icon, 0, {std::round(cx - w / 2), y + bob + (iconSize - h) / 2, w, h});
        y += iconSize + 18;
    }

    // Gold name with thin rules and diamonds on both sides.
    if (!tip.title.empty()) {
        float tw = (float)gfx_.textWidth(tip.title, 2);
        float tx = std::round(cx - tw / 2);
        app_.style_.goldText(tx, y, tip.title, 2);
        float ruleW = std::min(90.f, (viewW - tw) / 2 - 24);
        for (int side : {-1, 1}) {
            float x0 = side < 0 ? tx - 12 - ruleW : tx + tw + 12;
            gfx_.fillRect({x0, y + 7, ruleW, 1}, LINE);
            float dx = side < 0 ? tx - 8 : tx + tw + 7;
            gfx_.fillRect({dx - 1, y + 5, 3, 5}, LINE);
            gfx_.fillRect({dx - 2, y + 6, 5, 3}, LINE);
        }
    }
    y += 16 + 16;
    for (const std::string& line : lines) {
        gfx_.text(std::round(cx - gfx_.textWidth(line) / 2.f), y, line, TEXT);
        y += lineH;
    }
}

void GameApp::LoadingScene::drawCornerFire() {
    float viewW = (float)app_.viewW(), viewH = (float)app_.viewH();
    const std::string label = "Завантаження";
    float tw = (float)gfx_.textWidth(label);
    float x = std::round(viewW - tw - 20), y = viewH - 22;
    // The label breathes; the campfire icon flickers in its own light.
    float breath = 0.55f + 0.45f * std::sin(time_ * 2.2f);
    gfx_.text(x, y, label, {DIM.r, DIM.g, DIM.b, (uint8_t)(255 * (0.5f + 0.5f * breath))});
    float flicker = 0.7f + 0.2f * std::sin(time_ * 11.f) + 0.1f * std::sin(time_ * 23.f);
    gfx_.image(app_.engine.renderer.softLight(), {x - 30, y - 18, 32, 32}, {255, 110, 40, (uint8_t)(110 * flicker)});
    if (const Sprite* fire = app_.assets.find("item_campfire"))
        gfx_.spriteIn(*fire, 0, {x - 22, y - 5, 16, 16});
}
