// Pause menu (Esc in the game) and the settings screen (from the pause menu or the main menu):
// overlays drawn in the ornate menu style (menu_style.h) over the scene below them.
#include <algorithm>
#include <cmath>
#include <string>

#include "game_app.h"

using namespace px;

namespace {
constexpr float BTN_W = 300, BTN_H = 20, GAP = 4;
const char* onOff(bool v) { return v ? "Увімк" : "Вимк"; }

// A centered panel of `rows` steppers and `buttons` buttons under a heading, over the darkened scene below.
struct MenuPanel {
    MenuPanel(Engine& engine, MenuStyle& style, int rows, int buttons, float extra, std::string_view title)
        : gfx(engine.gfx), style(style) {
        int viewW = engine.viewW(), viewH = engine.viewH();
        gfx.fillRect({0, 0, (float)viewW, (float)viewH}, {6, 4, 8, 160});
        float h = 40 + rows * (BTN_H + GAP) + buttons * (MenuStyle::BUTTON_H + GAP) + extra;
        rect = {std::round((viewW - BTN_W - 24) / 2), std::round((viewH - h) / 2), BTN_W + 24, h};
        style.panel(rect);
        x = rect.x + 12, y = rect.y + 12;
        style.goldText(std::round(rect.x + (rect.w - gfx.textWidth(title, 2)) / 2), y - 2, title, 2);
        y += 24;
    }
    Rect row(float h = BTN_H) {
        Rect r{x, y, BTN_W, h};
        y += h + GAP;
        return r;
    }
    Rect button() { return row(MenuStyle::BUTTON_H); }

    Graphics& gfx;
    MenuStyle& style;
    Rect rect;
    float x, y;
};
}  // namespace

void GameApp::applyLook() {
    bool vignette = settings.getBool("graphics.vignette", true);
    bool grading = settings.getBool("graphics.grading", true);
    look_.vignette = vignette ? 0.35f : 0.f;
    look_.saturation = grading ? 1.12f : 1.f;
    look_.contrast = grading ? 1.06f : 1.f;
    if (PostEffect* post = engine.renderer.postEffect("post")) post->setParams(look_);
}

// ---- pause menu ----

class GameApp::PauseScene : public Scene {
public:
    explicit PauseScene(GameApp& app) : app_(app) {}
    const char* name() const override { return "pause"; }
    const char* inputContext() const override { return "menu"; }
    bool overlay() const override { return true; }
    // Single player: the pause menu pauses the world. Throwaway runs (--shot) keep it going behind the menu.
    bool pausesBelow() const override { return app_.persistent_; }

    void update(float) override {
        if (onTop() && app_.input.pressed("close")) scenes().pop();
    }

    void renderUi() override {
        if (!onTop()) return;  // the settings screen takes the place of the panel
        MenuPanel p(app_.engine, app_.style_, 0, 5, 6, "Пауза");
        MenuStyle& style = app_.style_;
        if (style.button(p.button(), "Продовжити")) scenes().pop();
        if (style.button(p.button(), "Налаштування")) app_.openSettings();
        if (style.button(p.button(), "Зберегти гру")) {
            app_.save();
            app_.game_.message("Гру збережено");
            scenes().pop();
        }
        if (style.button(p.button(), "Головне меню")) app_.returnToTitle();
        if (style.button(p.button(), "Вийти з гри")) app_.quit();
    }

private:
    GameApp& app_;
};

void GameApp::openPause() { scenes.push<PauseScene>(*this); }

// ---- settings ----

class GameApp::SettingsScene : public Scene {
public:
    explicit SettingsScene(GameApp& app) : app_(app) {}
    const char* name() const override { return "settings"; }
    const char* inputContext() const override { return "menu"; }
    bool overlay() const override { return true; }
    bool pausesBelow() const override { return false; }  // the main menu's embers keep rising behind it

    void onExit() override { app_.engine.saveSettings(); }
    void update(float) override {
        if (onTop() && app_.input.pressed("close")) scenes().pop();
    }
    void renderUi() override;

private:
    GameApp& app_;
};

void GameApp::openSettings() { scenes.push<SettingsScene>(*this); }

void GameApp::SettingsScene::renderUi() {
    if (!onTop()) return;  // the controls screen takes the place of the panel
    Engine& engine = app_.engine;
    Settings& settings = app_.settings;
    PixelUi& ui = app_.style_.ui;
    MenuPanel p(engine, app_.style_, 6, 2, 30, "Налаштування");

    bool shaders = engine.renderer.shadersRequested();
    if (ui.stepper(p.row(), "Шейдери", onOff(shaders))) engine.setShaders(!shaders);
    // Effects below only exist with shaders; greyed out otherwise.
    bool active = engine.renderer.shadersActive();
    bool vignette = settings.getBool("graphics.vignette", true), grading = settings.getBool("graphics.grading", true);
    if (ui.stepper(p.row(), "Віньєтка", onOff(vignette), active)) settings.set("graphics.vignette", !vignette), app_.applyLook();
    if (ui.stepper(p.row(), "Кольори", onOff(grading), active)) settings.set("graphics.grading", !grading), app_.applyLook();
    bool vsync = settings.getBool("graphics.vsync", true);
    if (ui.stepper(p.row(), "Верт. синхр.", onOff(vsync))) engine.setVsync(!vsync);
    if (int d = ui.stepper(p.row(), "Масштаб", "x" + std::to_string(engine.renderer.zoom()))) engine.setZoom(engine.renderer.zoom() + d);
    Audio& audio = app_.audio;
    int volume = (int)std::lround(audio.masterVolume * 10);
    if (int d = ui.stepper(p.row(), "Гучність", std::to_string(volume * 10) + "%")) {
        audio.masterVolume = std::clamp(volume + d, 0, 10) / 10.f;
        audio.play("ui_click");
    }
    if (app_.style_.button(p.button(), "Керування")) app_.openControls();
    if (app_.style_.button(p.button(), "Назад")) scenes().pop();

    // What is actually running, so it is clear when shaders could not start.
    auto line = [&](const std::string& s, Color c) {
        p.gfx.text(std::round(p.rect.x + (p.rect.w - p.gfx.textWidth(s)) / 2), p.y + 2, s, c);
        p.y += 11;
    };
    line("Рендер: " + engine.renderer.name(), {170, 160, 150, 255});
    if (shaders && !active)
        line(engine.renderer.name().starts_with("gpu") ? "Шейдер не скомпільовано" : "Vulkan недоступний", {230, 140, 110, 255});
}
