// Main menu: a night scene (data/sprites/ui/menu_background.png: ComfyUI concept repainted as
// clean pixel art by tools/art/menu_background.py, shown at a whole-number scale) brought to life
// with drifting fog, pulsing lava light, rising embers and a vignette (menu_backdrop.h), plus the
// game title and the menu on the dark left side. Mouse or W/S + Enter.
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include "core/clock.h"
#include "game_app.h"

using namespace px;

namespace {
// Spots in the background art (its own pixel coordinates) that glow: lava path, windows, moon.
constexpr SceneGlow TITLE_GLOWS[] = {
    {200, 180, 60, {255, 110, 30, 255}, 1.0f}, {215, 150, 35, {255, 120, 40, 255}, 1.3f},
    {182, 165, 30, {255, 90, 20, 255}, 0.8f},  {228, 75, 20, {255, 150, 60, 255}, 1.7f},
    {189, 70, 13, {255, 140, 60, 255}, 2.1f},  {252, 60, 13, {255, 140, 60, 255}, 1.9f},
    {60, 180, 45, {255, 90, 25, 255}, 0.6f},   {200, 24, 75, {120, 150, 210, 255}, 0},
};
}  // namespace

class GameApp::TitleScene : public Scene {
public:
    void fadeIn() { shownAt_ = app_.time(); }
    explicit TitleScene(GameApp& app) : app_(app), gfx_(app.gfx), input_(app.input) {}
    const char* name() const override { return "title"; }
    const char* inputContext() const override { return "menu"; }

    void onEnter() override {
        app_.audio.playMusic("menu_music");
        shownAt_ = app_.time();
    }
    void onExit() override { app_.audio.stopMusic(); }  // the creator only covers the menu: the music plays on

    void update(float dt) override;
    void render() override { app_.backdrop_.draw("menu_background", TITLE_GLOWS, std::size(TITLE_GLOWS), 0.62f); }
    void renderLightMap(float) override { app_.backdrop_.drawLightMap(); }
    void renderUi() override;

private:
    enum class Action { Continue, Heroes, Settings, Quit };
    struct Item {
        const char* label;
        Action action;
    };
    std::vector<Item> items() const;
    void activate(Action a);

    GameApp& app_;
    Graphics& gfx_;
    Input& input_;
    int selected_ = 0;
    Vec2 lastMouse_;
    float shownAt_ = 0;  // the menu fades in from black
};

// A yes/no question over the scene below ("start a new world?", "delete the hero?").
class GameApp::ConfirmScene : public Scene {
public:
    ConfirmScene(GameApp& app, std::string question, std::string note, std::function<void()> yes)
        : app_(app), question_(std::move(question)), note_(std::move(note)), yes_(std::move(yes)) {}
    const char* name() const override { return "confirm"; }
    const char* inputContext() const override { return "menu"; }
    bool overlay() const override { return true; }
    bool pausesBelow() const override { return false; }

    void update(float) override {
        if (!onTop()) return;
        if (app_.input.pressed("close")) scenes().pop();
        else if (app_.input.pressed("menu_select")) yes();
    }
    void renderUi() override;

private:
    void yes() {
        app_.audio.play("ui_click");
        auto yes = std::move(yes_);  // popping destroys this scene
        scenes().pop();
        yes();
    }
    GameApp& app_;
    std::string question_, note_;
    std::function<void()> yes_;
};

// "Press any key" over the menu art: what a normal start shows first. It covers the main menu
// (so the menu music is already playing) and uncovers it with a fade through black.
class GameApp::PressStartScene : public Scene {
public:
    explicit PressStartScene(GameApp& app) : app_(app), gfx_(app.gfx), input_(app.input) {}
    const char* name() const override { return "press start"; }
    const char* inputContext() const override { return "menu"; }

    void update(float dt) override;
    void render() override { app_.backdrop_.draw("menu_background", TITLE_GLOWS, std::size(TITLE_GLOWS), 0); }
    void renderLightMap(float) override { app_.backdrop_.drawLightMap(); }
    void renderUi() override;

private:
    static constexpr float FADE = 0.5f;
    GameApp& app_;
    Graphics& gfx_;
    Input& input_;
    float time_ = 0, leaving_ = -1;  // leaving_: when the key was pressed, -1 = not yet
};

void GameApp::openTitle() {
    scenes.clear();
    scenes.push<TitleScene>(*this);
}

void GameApp::openConfirm(std::string question, std::string note, std::function<void()> yes) {
    scenes.push<ConfirmScene>(*this, std::move(question), std::move(note), std::move(yes));
}

void GameApp::openPressStart() {
    openTitle();
    scenes.push<PressStartScene>(*this);
}

void GameApp::PressStartScene::update(float dt) {
    time_ += dt;
    app_.backdrop_.updateEmbers(dt);
    if (!onTop()) return;
    if (input_.pressed("screenshot"))
        app_.engine.screenshot.request(app_.engine.userPath("screenshot_" + std::to_string(wallClockMs()) + ".png"));
    // Any key, click, tap or gamepad button (but not the console or screenshot keys) goes on.
    bool tool = input_.pressed("console") || input_.pressed("screenshot");
    if (leaving_ < 0 && time_ > FADE && input_.anyPressed && !tool) {
        leaving_ = time_;
        app_.audio.play("ui_click");
    }
    if (leaving_ >= 0 && time_ - leaving_ >= FADE) {
        if (auto* title = scenes().find<TitleScene>()) title->fadeIn();
        scenes().pop();
    }
}

void GameApp::PressStartScene::renderUi() {
    float viewW = (float)app_.viewW(), viewH = (float)app_.viewH();
    gfx_.fillRect({0, 0, viewW, viewH}, {4, 2, 6, 110});  // a darker scene, so the title stands out

    // The title, big and centred, in its ember aura.
    const std::string title = "PIXEL REALM";
    int scale = std::clamp((int)std::lround(viewW * 0.6f / gfx_.textWidth(title)), 2, 8);
    float tw = (float)gfx_.textWidth(title, scale);
    float tx = std::round((viewW - tw) / 2), ty = std::round(viewH * 0.3f);
    Rect aura{tx - tw * 0.15f, ty - 8.f * scale, tw * 1.3f, 8.f * scale * 3};
    gfx_.image(app_.engine.renderer.softLight(), aura, {255, 110, 40, (uint8_t)(70 + 30 * std::sin(time_ * 1.3f))});
    app_.style_.goldText(tx, ty, title, scale);
    const std::string tagline = "виживання · крафт · пригоди";
    float lineY = ty + 8.f * scale + 12;
    gfx_.fillRect({tx, lineY, tw, 1}, {170, 110, 50, 200});
    gfx_.text(std::round((viewW - gfx_.textWidth(tagline)) / 2), lineY + 8, tagline, {200, 170, 130, 230});

    // The prompt breathes slowly; after a press it flashes quickly.
    const std::string prompt = "— Натисни будь-яку клавішу —";
    float k = leaving_ < 0 ? 0.5f + 0.5f * std::sin(time_ * 2.4f) : (std::sin(time_ * 30.f) > 0 ? 1.f : 0.3f);
    float px = std::round((viewW - gfx_.textWidth(prompt)) / 2), py = std::round(viewH * 0.72f);
    gfx_.image(app_.engine.renderer.softLight(), {px - 20, py - 16, gfx_.textWidth(prompt) + 40.f, 40},
               {255, 120, 50, (uint8_t)(40 * k)});
    gfx_.text(px, py, prompt, {255, 228, 150, (uint8_t)(110 + 145 * k)});

    const std::string version = "Версія 0.3 · ранній доступ";
    gfx_.text(viewW - gfx_.textWidth(version) - 8, viewH - 14, version, {150, 130, 110, 200});

    // In from black at the start, out to black after the press.
    float fade = std::max(1.f - std::clamp(time_ / 1.2f, 0.f, 1.f), leaving_ < 0 ? 0.f : std::clamp((time_ - leaving_) / FADE, 0.f, 1.f));
    if (fade > 0) gfx_.fillRect({0, 0, viewW, viewH}, {0, 0, 0, (uint8_t)(255 * fade)});
}

std::vector<GameApp::TitleScene::Item> GameApp::TitleScene::items() const {
    std::vector<Item> items;
    if (app_.hasSave_) items.push_back({"Продовжити", Action::Continue});
    items.push_back({"Персонажі", Action::Heroes});
    items.push_back({"Налаштування", Action::Settings});
    items.push_back({"Вийти", Action::Quit});
    return items;
}

void GameApp::TitleScene::activate(Action a) {
    app_.audio.play("ui_click");
    switch (a) {
    case Action::Continue: app_.startGame(true); break;
    case Action::Heroes: app_.openHeroSelect(); break;
    case Action::Settings: app_.openSettings(); break;
    case Action::Quit: app_.quit(); break;
    }
}

void GameApp::TitleScene::update(float dt) {
    // The embers keep rising behind the settings.
    app_.backdrop_.updateEmbers(dt);
    if (!onTop()) return;
    if (input_.pressed("screenshot"))
        app_.engine.screenshot.request(app_.engine.userPath("screenshot_" + std::to_string(wallClockMs()) + ".png"));

    // Keyboard navigation (the mouse is handled while drawing, where the buttons are known).
    auto list = items();
    int n = (int)list.size();
    selected_ = std::clamp(selected_, 0, n - 1);
    if (input_.pressed("menu_up")) selected_ = (selected_ + n - 1) % n, app_.audio.play("ui_hover");
    if (input_.pressed("menu_down")) selected_ = (selected_ + 1) % n, app_.audio.play("ui_hover");
    if (input_.pressed("menu_select")) activate(list[selected_].action);
}

void GameApp::TitleScene::renderUi() {
    int viewW = app_.viewW(), viewH = app_.viewH();
    float time = app_.time();
    MenuStyle& style = app_.style_;
    // Title: big gold pixel letters with a pulsing ember aura behind them.
    const std::string title = "PIXEL REALM";
    int scale = std::clamp((int)std::lround(viewW * 0.42f / gfx_.textWidth(title)), 2, 6);
    float tw = (float)gfx_.textWidth(title, scale);
    float tx = std::round(std::max(16.f, viewW * 0.07f)), ty = std::round(viewH * 0.15f);
    Rect aura{tx - tw * 0.15f, ty - 8.f * scale, tw * 1.3f, 8.f * scale * 3};
    gfx_.image(app_.engine.renderer.softLight(), aura, {255, 110, 40, (uint8_t)(70 + 30 * std::sin(time * 1.3f))});
    style.goldText(tx, ty, title, scale);

    const std::string tagline = "виживання · крафт · пригоди";
    float lineY = ty + 8.f * scale + 10;
    gfx_.fillRect({tx, lineY, tw, 1}, {170, 110, 50, 200});
    gfx_.text(std::round(tx + (tw - gfx_.textWidth(tagline)) / 2), lineY + 6, tagline, {200, 170, 130, 230});

    // Menu buttons.
    auto list = items();
    const float bw = std::max(170.f, std::min(tw, 220.f)), bh = MenuStyle::BUTTON_H, gap = 4;
    float bx = std::round(tx + (tw - bw) / 2), by = std::round(lineY + 34);
    bool interactive = onTop();
    // Hovering selects only when the mouse actually moves, so a resting cursor never fights the keyboard.
    bool mouseMoved = std::abs(input_.mouseView.x - lastMouse_.x) + std::abs(input_.mouseView.y - lastMouse_.y) > 0.5f;
    lastMouse_ = input_.mouseView;
    for (int i = 0; i < (int)list.size(); ++i) {
        Rect r{bx, by + i * (bh + gap), bw, bh};
        if (interactive && mouseMoved && style.ui.hovered(r) && selected_ != i) {
            selected_ = i;
            app_.audio.play("ui_hover");
        }
        if (style.button(r, list[i].label, interactive && selected_ == i, interactive)) activate(list[i].action);
    }

    // Footer.
    gfx_.text(8, viewH - 14, "W/S або мишка — вибір,  Enter — підтвердити", {150, 130, 110, 200});
    const std::string version = "Версія 0.3 · ранній доступ";
    gfx_.text(viewW - gfx_.textWidth(version) - 8, viewH - 14, version, {150, 130, 110, 200});

    float fade = 1.f - std::clamp((time - shownAt_) / 0.8f, 0.f, 1.f);
    if (fade > 0) gfx_.fillRect({0, 0, (float)viewW, (float)viewH}, {0, 0, 0, (uint8_t)(255 * fade)});
}

void GameApp::ConfirmScene::renderUi() {
    Graphics& gfx = app_.gfx;
    MenuStyle& style = app_.style_;
    int viewW = app_.viewW(), viewH = app_.viewH();
    gfx.fillRect({0, 0, (float)viewW, (float)viewH}, {4, 2, 6, 150});
    Rect p{std::round(viewW / 2.f - 150), std::round(viewH / 2.f - 58), 300, 116};
    style.panel(p);
    style.goldText(std::round(p.x + (p.w - gfx.textWidth(question_, 2)) / 2), p.y + 14, question_, 2);
    gfx.text(std::round(p.x + (p.w - gfx.textWidth(note_)) / 2), p.y + 40, note_, {210, 190, 170, 255});
    if (style.button({p.x + 30, p.y + 62, 110, MenuStyle::BUTTON_H}, "Так")) yes();
    if (style.button({p.x + 160, p.y + 62, 110, MenuStyle::BUTTON_H}, "Ні")) scenes().pop();
}
