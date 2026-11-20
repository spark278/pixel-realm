// Heroes screen ("Персонажі" in the main menu): every hero the player made stands in the tavern on a
// turning carousel. The chosen one stands in front, in the middle, in the firelight; the others stand
// around the circle, smaller and darker the farther back they are. After the last hero stands a grey
// circle with a plus: in front, Enter (or a click) opens the creator. Left / right (or the arrows)
// turn the carousel. Heroes live in heroes.txt, apart from the world (sim/heroes.h).
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "core/clock.h"
#include "core/files.h"
#include "core/log.h"
#include "game_app.h"

using namespace px;

namespace {
constexpr float PI = 3.14159265f;
}  // namespace

class GameApp::HeroSelectScene : public Scene {
public:
    explicit HeroSelectScene(GameApp& app) : app_(app), gfx_(app.gfx), input_(app.input) {}
    const char* name() const override { return "heroes"; }
    const char* inputContext() const override { return "menu"; }

    void onEnter() override {
        app_.backdrop_.clearEmbers();  // indoors, like the creator
        app_.applyHeroLooks();
        snap();
        shownAt_ = app_.time();
        // --heroes-turn K: turn the carousel by K a second after start (screenshots of the turn).
        if (app_.args.has("--heroes-turn")) pendingTurn_ = std::stoi(app_.args.value("--heroes-turn"));
        // --slot-art <png under data/>: try a picture for the plus place (previews of art_prototype/hero_slot/).
        int w, h;
        std::vector<uint8_t> rgba;
        if (app_.args.has("--slot-art") && app_.assets.imagePixels(app_.args.value("--slot-art"), w, h, rgba))
            app_.assets.setRuntimeSprite("hero_slot", w, h, std::move(rgba), 1, CharacterArt::FOOT_X, CharacterArt::FOOT_Y);
    }

    void update(float dt) override;
    // The rug's centre in the middle of the screen: the chosen hero stands on it.
    void render() override { app_.drawTavern(0, {std::round(app_.viewW() * 0.5f), std::round(app_.viewH() * 0.68f)}); }
    void renderLightMap(float) override { app_.backdrop_.drawLightMap(); }
    void renderUi() override;

private:
    int count() const { return (int)app_.heroes_.heroes.size(); }
    // The places on the carousel: the heroes, then the plus (unless the roster is full).
    int slots() const { return count() + !app_.heroes_.full(); }
    // Three places and more stand on a full circle; one or two stand side by side on an arc.
    bool ring() const { return slots() >= 3; }
    int chosen() const {
        int m = slots();
        return m ? (turn_ % m + m) % m : 0;
    }
    bool plusChosen() const { return chosen() == count(); }
    // The turn to place `target`: the short way round on a ring.
    int towards(int target) const {
        int m = slots(), d = target - chosen();
        return ring() ? ((d % m) + m + m / 2) % m - m / 2 : d;
    }
    void snap() {
        turn_ = app_.heroes_.last;
        rot_ = (float)turn_;
        known_ = count();
    }
    void turn(int d);
    void play();
    void create() {
        app_.audio.play("ui_click");
        app_.openCreator();
    }
    void drawPlus(Rect dst, float x, float feet, float scale, float lit, bool front, float time);
    void newWorld();
    void remove();
    void goBack() {
        app_.audio.play("ui_click");
        scenes().pop();  // to the main menu below
    }

    GameApp& app_;
    Graphics& gfx_;
    Input& input_;
    // The carousel turns to turn_ (a place). On a ring it counts on past the ends, so going from the
    // last place to the first keeps turning the same way instead of spinning back.
    int turn_ = 0;
    float rot_ = 0;  // the shown rotation (in places), easing to turn_
    int known_ = 0;  // heroes at the last update: a deleted hero snaps the carousel, a new one turns it
    int pendingTurn_ = 0;
    float shownAt_ = 0;
};

void GameApp::openHeroSelect() { scenes.push<HeroSelectScene>(*this); }

void GameApp::loadHeroes() {
    heroesPath_ = engine.userPath("heroes.txt");
    if (auto text = Files::readAbsolute(heroesPath_)) {
        heroes_ = HeroRoster::parse(*text);
        return;
    }
    // Before the roster the only hero lived in the world save: they become the first hero.
    Appearance saved;
    if (hasSave_ && Game::readAppearance(savePath_, saved)) {
        heroes_.heroes.push_back(saved);
        saveHeroes();
    }
}

void GameApp::saveHeroes() {
    if (persistent_ && !Files::writeAbsolute(heroesPath_, heroes_.serialize())) Log::error("Save failed: {}", heroesPath_);
}

void GameApp::applyHeroLooks() {
    for (size_t i = 0; i < heroes_.heroes.size(); ++i)
        characters_.apply(assets, characters_.valid(heroes_.heroes[i]), "hero" + std::to_string(i));
}

void GameApp::addHero(const Appearance& look) {
    if (heroes_.full()) return;
    heroes_.heroes.push_back(look);
    heroes_.last = (int)heroes_.heroes.size() - 1;
    saveHeroes();
    applyHeroLooks();
}

void GameApp::HeroSelectScene::turn(int d) {
    int m = slots();
    if (m < 2 || d == 0) return;
    turn_ = ring() ? turn_ + d : ((turn_ + d) % m + m) % m;
    if (!plusChosen()) app_.heroes_.last = chosen();
    app_.audio.play("ui_hover");
}

// The place for a new hero, standing where a hero would: the "hero_slot" sprite (a hero-sized
// frame, data/sprites), or a grey circle with a plus while there is none.
void GameApp::HeroSelectScene::drawPlus(Rect dst, float x, float feet, float scale, float lit, bool front, float time) {
    float glow = front ? 0.12f + 0.08f * std::sin(time * 2.5f) : 0;  // the one in front breathes a little
    if (const Sprite* art = app_.assets.find("hero_slot")) {
        uint8_t c = (uint8_t)std::clamp(255 * (lit + glow * 0.5f), 0.f, 255.f);
        gfx_.spriteIn(*art, 0, dst, {c, c, c, 255});
        return;
    }
    auto grey = [&](float v, uint8_t a) {
        uint8_t c = (uint8_t)std::clamp(v * (lit + glow), 0.f, 255.f);
        return Color{c, c, (uint8_t)std::min(255.f, c * 1.04f), a};
    };
    // A pixel disc, row by row.
    auto disc = [&](float cy, int r, Color c) {
        for (int dy = -r; dy <= r; ++dy) {
            float half = std::floor(std::sqrt((float)(r * r - dy * dy)) + 0.5f);
            gfx_.fillRect({std::round(x - half), std::round(cy) + dy, half * 2, 1}, c);
        }
    };
    int r = (int)std::round(14 * scale);
    float cy = feet - CharacterArt::H * scale * 0.42f;
    disc(cy, r, grey(150, 235));                                         // rim
    disc(cy, r - std::max(2, (int)std::round(scale)), grey(78, 225));  // face
    float t = std::max(2.f, std::round(2.5f * scale)), l = std::round(r * 1.1f);
    gfx_.fillRect({std::round(x - l / 2), std::round(cy - t / 2), l, t}, grey(205, 255));
    gfx_.fillRect({std::round(x - t / 2), std::round(cy - l / 2), t, l}, grey(205, 255));
}

// The chosen hero plays: in the saved world if there is one (taking it over), else in a new one.
void GameApp::HeroSelectScene::play() {
    if (plusChosen()) return create();
    app_.audio.play("ui_click");
    app_.saveHeroes();  // remembers the chosen hero
    app_.startGame(app_.hasSave_, app_.heroes_.heroes[chosen()]);
}

void GameApp::HeroSelectScene::newWorld() {
    if (plusChosen()) return;
    app_.audio.play("ui_click");
    GameApp& app = app_;
    Appearance hero = app.heroes_.heroes[chosen()];
    app.openConfirm("Почати новий світ?", "Поточний світ буде замінено.", [&app, hero] {
        app.saveHeroes();
        app.startGame(false, hero);
    });
}

void GameApp::HeroSelectScene::remove() {
    if (plusChosen()) return;
    app_.audio.play("ui_click");
    GameApp& app = app_;
    int i = chosen();
    app.openConfirm("Видалити героя?", app.heroes_.heroes[i].name + " зникне назавжди.", [&app, i] {
        HeroRoster& r = app.heroes_;
        r.heroes.erase(r.heroes.begin() + i);
        r.last = std::clamp(i, 0, std::max(0, (int)r.heroes.size() - 1));
        app.saveHeroes();
        app.applyHeroLooks();
    });
}

void GameApp::HeroSelectScene::update(float dt) {
    // A hero made in the creator stands where the plus was (or turns into view); after a deletion
    // the carousel stands still.
    int n = count();
    if (n < known_) snap();
    else if (n > known_) {
        known_ = n;
        turn_ = ring() ? turn_ + towards(app_.heroes_.last) : app_.heroes_.last;
    }
    rot_ += (turn_ - rot_) * (1.f - std::exp(-dt * 7.f));
    if (std::abs(turn_ - rot_) < 0.001f) rot_ = (float)turn_;

    if (!onTop()) return;
    if (input_.pressed("screenshot"))
        app_.engine.screenshot.request(app_.engine.userPath("screenshot_" + std::to_string(wallClockMs()) + ".png"));
    if (pendingTurn_ && app_.time() > 1.f) turn(pendingTurn_), pendingTurn_ = 0;
    if (input_.pressed("close")) goBack();
    else if (input_.pressed("menu_left")) turn(-1);
    else if (input_.pressed("menu_right")) turn(1);
    else if (input_.pressed("menu_select")) play();
}

void GameApp::HeroSelectScene::renderUi() {
    const CharacterArt& art = app_.characters_;
    MenuStyle& style = app_.style_;
    float viewW = (float)app_.viewW(), viewH = (float)app_.viewH();
    float time = app_.time();
    bool interactive = onTop();
    int n = count(), m = slots();

    const std::string title = "Персонажі";
    style.goldText(std::round((viewW - gfx_.textWidth(title, 2)) / 2), 14, title, 2);

    // ---- the carousel ----
    int big = std::clamp((int)(viewH * 0.42f / CharacterArt::H), 2, 8);
    float cx = std::round(viewW * 0.5f), feet0 = std::round(viewH * 0.68f);
    float radius = std::min(viewW * 0.30f, big * CharacterArt::W * 2.6f);
    float step = ring() ? 2 * PI / m : PI * 0.4f;
    struct Spot {
        int i;
        float x, feet, scale, near;  // near: 1 in front, 0 at the back
    };
    std::vector<Spot> spots;
    for (int i = 0; i < m; ++i) {
        float a = (i - rot_) * step;
        if (ring()) a = std::remainder(a, 2 * PI);
        float near = (std::cos(a) + 1) / 2;
        // Perspective: the farther back, the closer to the middle and the higher up.
        spots.push_back({i, cx + std::sin(a) * radius * (0.6f + 0.4f * near), feet0 - (1 - near) * viewH * 0.17f,
                         big * (0.5f + 0.5f * near), near});
    }
    std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return a.near < b.near; });  // back first
    for (const Spot& s : spots) {
        // Firelight on the one in front; the farther back, the darker (towards the tavern's brown dusk).
        float lit = 0.28f + 0.72f * s.near * s.near;
        if (s.near > 0.9f) {
            float k = (s.near - 0.9f) * 10;
            gfx_.image(app_.engine.renderer.softLight(),
                       {s.x - 54.f * s.scale, s.feet - 90.f * s.scale, 108.f * s.scale, 108.f * s.scale},
                       {255, 140, 60, (uint8_t)(90 * k)});
        }
        gfx_.fillRect({std::round(s.x - 13 * s.scale), std::round(s.feet - 2 * s.scale), std::round(26 * s.scale),
                       std::round(4 * s.scale)},
                      {0, 0, 0, (uint8_t)(50 + 60 * s.near)});
        Rect dst{std::round(s.x - CharacterArt::FOOT_X * s.scale), std::round(s.feet - CharacterArt::FOOT_Y * s.scale),
                 std::round(CharacterArt::W * s.scale), std::round(CharacterArt::H * s.scale)};
        if (s.i == n) {
            drawPlus(dst, s.x, s.feet, s.scale, lit, s.near > 0.9f, time);
        } else {
            const Sprite& sprite = app_.assets.sprite("hero" + std::to_string(s.i) + "_front");
            int frame = CharacterArt::frameFor(false, 0, time + s.i * 0.37f);
            gfx_.spriteIn(sprite, frame, dst, {(uint8_t)(255 * lit), (uint8_t)(238 * lit), (uint8_t)(225 * lit), 255});
        }
        // A click on a place behind turns the carousel to it; on the plus in front it opens the creator.
        if (interactive && input_.mouseClicked && style.ui.hovered(dst)) {
            if (s.near < 0.9f) turn(towards(s.i));
            else if (s.i == n) return create();
        }
    }

    // ---- under the one in front: the hero's name (or "new hero"), the arrows either side of it ----
    std::string name = "Новий герой", about = "Enter або клік — створити", counter;
    if (!plusChosen()) {
        const Appearance& hero = app_.heroes_.heroes[chosen()];
        const CharacterArt::Body* body = art.body(hero.body);
        name = hero.name;
        about = body ? body->name : "";
        if (body && body->builds.size() > 1) about += " · " + art.buildName(hero.build);
        counter = std::to_string(chosen() + 1) + " / " + std::to_string(n);
    }
    float y = feet0 + 2.f * big + 6;
    style.goldText(std::round(cx - gfx_.textWidth(name, 2) / 2.f), y, name, 2);
    if (m > 1) {
        float wide = std::max({gfx_.textWidth(name, 2) / 2.f, gfx_.textWidth(about) / 2.f, 70.f});
        float off = std::round(wide + 14);
        if (style.arrow(cx - off - MenuStyle::ARROW_W, y, -1, interactive)) turn(-1);
        if (style.arrow(cx + off, y, 1, interactive)) turn(1);
    }
    gfx_.text(std::round(cx - gfx_.textWidth(about) / 2.f), y + 20, about, {210, 190, 170, 230});
    gfx_.text(std::round(cx - gfx_.textWidth(counter) / 2.f), y + 32, counter, {150, 130, 110, 220});

    // ---- buttons ----
    struct Button {
        const char* label;
        bool enabled;
        int id;
    };
    bool hero = !plusChosen();
    std::vector<Button> buttons = {{hero ? "Грати" : "Створити", true, 0}, {"Видалити", hero, 2}};
    if (app_.hasSave_) buttons.push_back({"Новий світ", hero, 3});
    buttons.push_back({"Назад", true, 4});
    const float gap = 6, bh = MenuStyle::BUTTON_H;
    float bw = std::min(124.f, (viewW - 16 - gap * (buttons.size() - 1)) / buttons.size());
    float total = bw * buttons.size() + gap * (buttons.size() - 1);
    float bx = std::round((viewW - total) / 2), by = std::round(viewH - 20 - bh);
    for (size_t k = 0; k < buttons.size(); ++k) {
        const Button& b = buttons[k];
        bool primary = b.id == 0;  // the one Enter presses
        if (!style.button({bx + k * (bw + gap), by, bw, bh}, b.label, interactive && primary, interactive && b.enabled)) continue;
        switch (b.id) {
        case 0: play(); return;  // the scenes are gone (or the creator covers this one)
        case 2: remove(); break;
        case 3: newWorld(); break;
        case 4: goBack(); return;
        }
    }

    gfx_.text(8, viewH - 14, "A/D або стрілки — вибір,  Enter — грати / створити,  Esc — назад", {150, 130, 110, 200});

    float fade = 1.f - std::clamp((time - shownAt_) / 0.5f, 0.f, 1.f);
    if (fade > 0) gfx_.fillRect({0, 0, viewW, viewH}, {0, 0, 0, (uint8_t)(255 * fade)});
}
