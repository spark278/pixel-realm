// Character creator, opened from the heroes screen: a tavern at night (tools/art/tavern_background.py), a big
// live preview of the hero and an ornate panel of options. Everything the options offer comes
// from data/sprites/characters/appearance.lua.
#include <algorithm>
#include <cmath>
#include <string>

#include "core/clock.h"
#include "game_app.h"

using namespace px;

namespace {
// The fireplace (a wide flicker and a hot core), the two lanterns, the candle on the counter, moonlight in the window.
const SceneGlow TAVERN_GLOWS[] = {
    {121, 114, 64, {255, 120, 40, 255}, 1.6f},
    {121, 116, 24, {255, 190, 90, 255}, 3.1f},
    {68, 64, 28, {255, 190, 100, 255}, 0.9f},
    {240, 64, 28, {255, 190, 100, 255}, 1.1f},
    {24, 98, 14, {255, 200, 110, 255}, 2.3f},
    {177, 76, 26, {120, 150, 220, 255}, 0},
};

template <class T>
int step(int value, int delta, const std::vector<T>& list) {
    int n = (int)list.size();
    return n ? ((value + delta) % n + n) % n : 0;
}
}  // namespace

class GameApp::CreatorScene : public Scene {
public:
    explicit CreatorScene(GameApp& app) : app_(app), gfx_(app.gfx), creator_(app.creator_) {}
    const char* name() const override { return "creator"; }
    const char* inputContext() const override { return "menu"; }

    void onEnter() override {
        app_.backdrop_.clearEmbers();  // indoors: no sparks drifting up the screen
        creator_ = app_.characters_.valid(Appearance{});
        if (app_.args.has("--creator-seed")) creator_ = app_.characters_.random((uint32_t)std::stoul(app_.args.value("--creator-seed")));
        app_.characters_.apply(app_.assets, creator_, "preview");
    }
    void onExit() override { app_.engine.window.setTextInput(false); }

    void update(float dt) override;
    // The hero stands on the rug, the fireplace beside them, left of the options panel.
    void render() override { app_.drawTavern(-0.6f, {std::round(app_.viewW() * 0.36f), std::round(app_.viewH() * 0.80f)}); }
    void renderLightMap(float) override { app_.backdrop_.drawLightMap(); }
    void renderUi() override;

private:
    void goBack() {
        scenes().pop();  // to the heroes below
        app_.audio.play("ui_click");
    }
    // The new hero joins the roster and the heroes screen below shows them.
    void finish() {
        if (creator_.name.empty()) creator_.name = app_.characters_.body(creator_.body)->defaultName;
        app_.addHero(app_.characters_.valid(creator_));
        goBack();
    }

    GameApp& app_;
    Graphics& gfx_;
    Appearance& creator_;
    bool nameFocused_ = false;
};

void GameApp::openCreator() { scenes.push<CreatorScene>(*this); }

// The tavern at the hero's pixel size (2x), the rug's centre under `feetView`.
void GameApp::drawTavern(float shade, Vec2 feetView) {
    backdrop_.draw("creator_background", TAVERN_GLOWS, std::size(TAVERN_GLOWS), shade, 0, {121, 140}, feetView);
}

void GameApp::CreatorScene::update(float) {
    if (app_.input.pressed("close")) {
        if (nameFocused_) nameFocused_ = false;
        else goBack();
    } else if (!nameFocused_ && app_.input.pressed("menu_select")) {
        finish();
        return;
    }
    app_.engine.window.setTextInput(nameFocused_);
}

void GameApp::CreatorScene::renderUi() {
    const CharacterArt& art = app_.characters_;
    MenuStyle& style = app_.style_;
    PixelUi& ui = style.ui;
    int viewW = app_.viewW(), viewH = app_.viewH();
    float time = app_.time();
    bool changed = false;

    // ---- preview: the hero walking in place, big; the back view small beside it ----
    int scale = std::clamp((int)(viewH * 0.42f / CharacterArt::H), 2, 8);
    float cx = std::round(viewW * 0.20f), feet = std::round(viewH * 0.80f);
    const Sprite& front = app_.assets.sprite("preview_front");
    const Sprite& back = app_.assets.sprite("preview_back");
    int frame = CharacterArt::frameFor(true, time * 1.2f, time);
    // Ground shadow and a warm rim of firelight.
    Rect glow{cx - 54.f * scale, feet - 90.f * scale, 108.f * scale, 108.f * scale};
    gfx_.image(app_.engine.renderer.softLight(), glow, {255, 140, 60, 90});
    gfx_.fillRect({cx - 14.f * scale, feet - 2.f * scale, 28.f * scale, 4.f * scale}, {0, 0, 0, 110});
    gfx_.spriteIn(front, frame, {cx - CharacterArt::FOOT_X * scale, feet - CharacterArt::FOOT_Y * scale,
                                (float)CharacterArt::W * scale, (float)CharacterArt::H * scale});
    int small = std::max(1, scale / 2);
    float bx = cx + (CharacterArt::W * 0.5f + 16.f) * scale;
    gfx_.spriteIn(back, 0, {bx - CharacterArt::FOOT_X * small, feet - CharacterArt::FOOT_Y * small,
                           (float)CharacterArt::W * small, (float)CharacterArt::H * small});
    gfx_.text(std::round(bx - gfx_.textWidth("ззаду") / 2.f), feet + 4, "ззаду", {170, 150, 130, 200});
    // Name plate above the hero.
    std::string shown = creator_.name.empty() ? "..." : creator_.name;
    style.goldText(std::round(cx - gfx_.textWidth(shown, 2) / 2.f), feet - CharacterArt::H * scale - 26, shown, 2);

    // ---- options panel ----
    const CharacterArt::Body* body = art.body(creator_.body);
    const float pw = 300, rowH = 20, gap = 4;
    int rows = 7 + (body && body->builds.size() > 1);
    float ph = 12 + 24 + rows * (rowH + gap) + 6 + 2 * (MenuStyle::BUTTON_H + 6) + 8;
    Rect panel{std::round(viewW - pw - 24 - std::max(8.f, viewW * 0.04f)), std::round((viewH - ph) / 2), pw + 24, ph};
    style.panel(panel);
    float x = panel.x + 12, y = panel.y + 12;
    style.goldText(std::round(panel.x + (panel.w - gfx_.textWidth("Створення героя", 2)) / 2), y - 2, "Створення героя", 2);
    y += 24;
    auto row = [&] {
        Rect r{x, y, pw, rowH};
        y += rowH + gap;
        return r;
    };

    ui.textField(row(), "Ім'я", creator_.name, nameFocused_, 16, time);

    if (int d = ui.stepper(row(), "Стать", body ? body->name : "?")) {
        int i = 0;
        for (int k = 0; k < (int)art.bodies().size(); ++k)
            if (art.bodies()[k].id == creator_.body) i = k;
        bool defaultName = body && creator_.name == body->defaultName;
        const CharacterArt::Body& next = art.bodies()[step(i, d, art.bodies())];
        creator_.body = next.id;
        creator_.hair = next.hair.empty() ? "" : next.hair[0];
        if (defaultName || creator_.name.empty()) creator_.name = next.defaultName;
        body = &next;
        changed = true;
    }
    if (body && !body->hair.empty()) {
        int i = (int)(std::find(body->hair.begin(), body->hair.end(), creator_.hair) - body->hair.begin());
        if (int d = ui.stepper(row(), "Зачіска", art.hairName(creator_.hair))) {
            creator_.hair = body->hair[step(i, d, body->hair)];
            changed = true;
        }
    }
    if (body && body->builds.size() > 1) {
        int i = (int)(std::find(body->builds.begin(), body->builds.end(), creator_.build) - body->builds.begin());
        if (int d = ui.stepper(row(), "Статура", art.buildName(creator_.build))) {
            creator_.build = body->builds[step(i, d, body->builds)];
            changed = true;
        }
    }
    auto palette = [&](const char* label, int& value, const std::vector<CharacterArt::Ramp>& list) {
        if (int d = ui.stepper(row(), label, list[std::clamp(value, 0, (int)list.size() - 1)].name)) {
            value = step(value, d, list);
            changed = true;
        }
    };
    palette("Колір волосся", creator_.hairColor, art.hairColors());
    palette("Шкіра", creator_.skin, art.skins());
    palette("Очі", creator_.eyes, art.eyeColors());
    palette("Білизна", creator_.underwear, art.underwear());

    y += 6;
    float half = (pw - 6) / 2;
    if (style.button({x, y, half, MenuStyle::BUTTON_H}, "Випадково")) {
        std::string keepName = creator_.name;
        bool defaultName = body && keepName == body->defaultName;
        creator_ = art.random(randomSeed());
        if (!defaultName && !keepName.empty()) creator_.name = keepName;
        app_.audio.play("ui_click");
        changed = true;
    }
    if (style.button({x + half + 6, y, half, MenuStyle::BUTTON_H}, "Назад")) goBack();
    y += MenuStyle::BUTTON_H + 6;
    if (style.button({x, y, pw, MenuStyle::BUTTON_H}, "Зберегти героя", true)) {
        finish();
        return;
    }

    if (changed) {
        creator_ = art.valid(creator_);
        app_.characters_.apply(app_.assets, creator_, "preview");
    }
    gfx_.text(8, viewH - 14, "Enter — зберегти,  Esc — назад", {150, 130, 110, 200});
}
