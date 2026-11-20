// The game itself: the world, the HUD and the editor. Esc opens the pause menu (menu.cpp).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

#include "core/clock.h"
#include "core/log.h"
#include "core/profiler.h"
#include "game_app.h"

using namespace px;

namespace {
constexpr float AUTOSAVE_EVERY = 60.f;
}  // namespace

class GameApp::PlayScene : public Scene {
public:
    explicit PlayScene(GameApp& app) : app_(app), game_(app.game_), input_(app.input) {
        // A phone may kill the game in the background without onExit: save when it goes there.
        suspended_ = app.engine.events.subscribe<AppSuspended>([this](const AppSuspended&) {
            app_.save();
            sinceSave_ = 0;
        });
    }
    const char* name() const override { return "play"; }
    const char* inputContext() const override { return app_.editor_.active ? "editor" : "game"; }

    // Leaving the game (to the main menu or at shutdown) always saves it.
    void onExit() override {
        app_.save();
        app_.editor_.active = false;
    }
    // Under the pause menu nothing is aimed at or pressed.
    void onCovered() override {
        pending_ = {};
        hoverObject_.reset();
        hoverTile_.reset();
        app_.hs_.hoverName.clear();
    }

    void update(float dt) override;
    void fixedTick(float dt) override;
    void render() override;
    void renderLightMap(float scale) override { app_.world_.drawLightMap(app_.engine.renderer.softLight(), scale); }
    void renderUi() override;

private:
    bool handleActions();  // false: the pause menu is opening
    void updateHover();
    bool updateTouch();  // phones, instead of updateHover; false: the pause menu is opening
    std::optional<Vec2i> nearestObject();  // what the touch hit button hits
    std::optional<Vec2i> placeTile();      // where the touch use button builds
    void processGameEvents();

    GameApp& app_;
    Game& game_;
    Input& input_;
    PlayerInput pending_;
    std::optional<Vec2i> hoverObject_, hoverTile_;
    bool touch_ = false;  // the touch controls are on (this frame)
    Vec2 touchMove_;      // the joystick, screen direction
    float sinceSave_ = 0, sinceUnload_ = 0;
    Subscription suspended_;
};

void GameApp::enterWorld() {
    scenes.clear();
    scenes.push<PlayScene>(*this);
}

void GameApp::startGame(bool resume, std::optional<Appearance> hero) {
    // A new world opens through the loading screen; a saved one opens straight away.
    if (!resume) return openLoading([this, hero] { prepareGame(false, hero); }, [this] { enterWorld(); }, 3.5f);
    prepareGame(true, hero);
    enterWorld();
}

void GameApp::prepareGame(bool resume, const std::optional<Appearance>& hero) {
    bool loaded = resume && game_.loadFrom(savePath_);
    if (loaded) Log::info("Loaded {}", savePath_);
    if (!loaded) {
        uint32_t seed = randomSeed();
        game_.newWorld(seed, characters_.valid(hero.value_or(Appearance{})));
        Log::info("New world, seed {}", seed);
    } else if (hero) {
        game_.player().appearance = characters_.valid(*hero);  // the chosen hero takes over the saved world
    }
    applyPlayerLook();
    camera_ = game_.player().pos;
    newSeed_ = (int)game_.world().seed();
    hs_ = HudState{};
    hs_.showHelp = !loaded;
    if (!loaded) save();  // so "Continue" finds this world even if the game crashes
    hasSave_ = true;
}

bool GameApp::PlayScene::handleActions() {
    Editor& editor = app_.editor_;
    HudState& hs = app_.hs_;
    if (input_.pressed("editor")) editor.active = !editor.active;
    if (input_.pressed("help")) hs.showHelp = !hs.showHelp;
    if (input_.pressed("close")) {
        // Esc: close the crafting window if it is open, otherwise open the pause menu.
        if (hs.craftingOpen) hs.craftingOpen = false;
        else {
            app_.openPause();
            return false;
        }
    }
    if (input_.pressed("craft") && !editor.active) hs.craftingOpen = !hs.craftingOpen;
    if (input_.pressed("zoom_in")) app_.engine.setZoom(app_.engine.renderer.zoom() + 1);
    if (input_.pressed("zoom_out")) app_.engine.setZoom(app_.engine.renderer.zoom() - 1);
    if (input_.pressed("save")) {
        app_.save();
        game_.message("Гру збережено");
    }
    if (input_.pressed("screenshot")) {
        app_.engine.screenshot.request(app_.engine.userPath("screenshot_" + std::to_string(wallClockMs()) + ".png"));
        game_.message("Скріншот збережено");
    }
    bool ctrl = input_.ctrlDown();
    if (editor.active && ctrl && input_.pressed("undo")) editor.undo(game_);

    if (!editor.active) {
        for (int i = 0; i < HOTBAR_SIZE; ++i)
            if (input_.pressed("slot_" + std::to_string(i + 1))) pending_.selectSlot = i;
        int sel = game_.player().selected;
        if (input_.pressed("slot_next")) pending_.selectSlot = (sel + 1) % HOTBAR_SIZE;
        if (input_.pressed("slot_prev")) pending_.selectSlot = (sel + HOTBAR_SIZE - 1) % HOTBAR_SIZE;
        if (input_.pressed("primary") && hs.craftingOpen && hs.hoveredRecipe >= 0) {
            pending_.craftRecipe = hs.hoveredRecipe;
            app_.audio.play("ui_click");
        }
    }
    return true;
}

void GameApp::PlayScene::updateHover() {
    HudState& hs = app_.hs_;
    Vec2 mouse = input_.mouseView;
    int viewW = app_.viewW(), viewH = app_.viewH();
    bool overUi = !input_.mouseInView || (!app_.editor_.active && app_.hud_.blocksMouse(mouse, game_, viewW, viewH, hs));
    hs.hoveredRecipe = hs.craftingOpen && input_.mouseInView ? app_.hud_.recipeAt(mouse, game_, viewW) : -1;
    hoverObject_.reset();
    hoverTile_.reset();
    if (overUi) {
        hs.hoverName.clear();
        return;
    }
    hoverObject_ = app_.world_.pickObject(mouse);
    Vec2 w = app_.world_.viewToWorld(mouse);
    hoverTile_ = Vec2i{(int)std::floor(w.x), (int)std::floor(w.y)};
    hs.hoverName = hoverObject_ ? game_.content().object(game_.world().object(hoverObject_->x, hoverObject_->y)).name : "";
}

bool GameApp::PlayScene::updateTouch() {
    HudState& hs = app_.hs_;
    Hud& hud = app_.hud_;
    int viewW = app_.viewW(), viewH = app_.viewH();
    TouchControls::Result t = app_.touch_.update(input_, viewW, viewH, [&](Vec2 p) {
        return hud.blocksMouse(p, game_, viewW, viewH, hs);
    });
    if (t.pause) {
        app_.openPause();
        return false;
    }
    if (t.help) hs.showHelp = !hs.showHelp;
    if (t.craft) hs.craftingOpen = !hs.craftingOpen;
    if (t.zoom) app_.engine.setZoom(app_.engine.renderer.zoom() + t.zoom);
    if (t.hudTap) {
        int slot = hud.slotAt(*t.hudTap, viewW, viewH);
        if (slot >= 0) pending_.selectSlot = slot;
        int recipe = hs.craftingOpen ? hud.recipeAt(*t.hudTap, game_, viewW) : -1;
        if (recipe >= 0) {
            pending_.craftRecipe = recipe;
            app_.audio.play("ui_click");
        }
    }
    hs.hoveredRecipe = -1;
    touchMove_ = t.move;

    // A finger on the world aims like the mouse; otherwise the highlight shows what "Бити" would hit.
    std::optional<Vec2i> autoObject = nearestObject();
    hoverObject_.reset();
    hoverTile_.reset();
    if (t.worldFinger) {
        hoverObject_ = app_.world_.pickObject(*t.worldFinger);
        Vec2 w = app_.world_.viewToWorld(*t.worldFinger);
        hoverTile_ = Vec2i{(int)std::floor(w.x), (int)std::floor(w.y)};
    } else {
        hoverObject_ = autoObject;
    }
    hs.hoverName = hoverObject_ ? game_.content().object(game_.world().object(hoverObject_->x, hoverObject_->y)).name : "";

    pending_.primary = false;
    pending_.secondary = false;
    if (t.primary && autoObject) pending_.primary = true, pending_.primaryTile = *autoObject;
    else if (t.worldFinger && hoverObject_) pending_.primary = true, pending_.primaryTile = *hoverObject_;

    const InventorySlot& slot = game_.player().slots[game_.player().selected];
    bool places = slot.item != NONE && game_.content().item(slot.item).places != NONE;
    if (t.secondary) {
        // Food is eaten anywhere; a block goes onto a free tile in front of the hero.
        std::optional<Vec2i> tile = places ? placeTile() : std::optional<Vec2i>{Vec2i{}};
        if (tile) pending_.secondary = true, pending_.secondaryTile = *tile;
    } else if (t.worldFinger && !hoverObject_ && hoverTile_ && places) {
        pending_.secondary = true, pending_.secondaryTile = *hoverTile_;
    }
    return true;
}

std::optional<Vec2i> GameApp::PlayScene::nearestObject() {
    const Player& p = game_.player();
    int r = (int)std::ceil(game_.content().rules.reach);
    std::optional<Vec2i> best;
    float bestScore = 1e9f;
    for (int y = (int)std::floor(p.pos.y) - r; y <= (int)std::floor(p.pos.y) + r; ++y)
        for (int x = (int)std::floor(p.pos.x) - r; x <= (int)std::floor(p.pos.x) + r; ++x) {
            if (game_.world().object(x, y) == NONE || !game_.inReach({x, y})) continue;
            Vec2 d = Vec2{x + 0.5f, y + 0.5f} - p.pos;
            Vec2 n = d.normalized();
            // Near first, and what the hero faces before what is behind.
            float score = d.length() - 0.8f * (n.x * p.facing.x + n.y * p.facing.y);
            if (score < bestScore) bestScore = score, best = Vec2i{x, y};
        }
    return best;
}

std::optional<Vec2i> GameApp::PlayScene::placeTile() {
    const Player& p = game_.player();
    int r = (int)std::ceil(game_.content().rules.reach);
    Vec2i own{(int)std::floor(p.pos.x), (int)std::floor(p.pos.y)};
    std::optional<Vec2i> best;
    float bestScore = 1e9f;
    for (int y = own.y - r; y <= own.y + r; ++y)
        for (int x = own.x - r; x <= own.x + r; ++x) {
            if (Vec2i{x, y} == own || !game_.inReach({x, y})) continue;
            if (game_.world().object(x, y) != NONE || game_.world().isBlocked(x, y)) continue;
            Vec2 d = Vec2{x + 0.5f, y + 0.5f} - p.pos;
            Vec2 n = d.normalized();
            // The free tile right in front of the hero.
            float score = std::abs(d.length() - 1.f) - 1.5f * (n.x * p.facing.x + n.y * p.facing.y);
            if (score < bestScore) bestScore = score, best = Vec2i{x, y};
        }
    return best;
}

void GameApp::PlayScene::update(float dt) {
    // Under a menu that lets the world run on (--shot runs), the game takes no input and does no upkeep.
    if (!onTop()) return;
    touch_ = !app_.editor_.active && app_.touch_.shown(input_);
    app_.hs_.touchUi = touch_;
    if (!handleActions() || (touch_ && !updateTouch())) {
        onCovered();  // already now, so this frame's ticks don't move the player
        return;
    }
    if (!touch_) updateHover();

    Editor& editor = app_.editor_;
    Vec2& camera = app_.camera_;
    // Keys give 0 or 1, a stick anything between (the game walks at one speed, so only its direction counts).
    Vec2 dir{input_.value("move_right") - input_.value("move_left"), input_.value("move_down") - input_.value("move_up")};
    if (touch_) dir = dir + touchMove_;
    // --walk x,y: walk that way on screen without keys (automated checks of the hero's views).
    if (app_.args.has("--walk")) std::sscanf(app_.args.value("--walk").c_str(), "%f,%f", &dir.x, &dir.y);
    Vec2 worldDir = iso::toWorld(dir.x, dir.y).normalized();
    if (editor.active) {
        // The editor flies the camera; the player stands still.
        camera = camera + worldDir * (editor.cameraSpeed * dt);
        pending_.move = {};
        pending_.primary = pending_.secondary = false;
        editor.update(game_, hoverTile_, input_.down("primary"));
    } else if (touch_) {
        pending_.move = worldDir;  // hitting and building were picked by updateTouch
    } else {
        pending_.move = worldDir;
        pending_.primary = input_.down("primary") && hoverObject_.has_value();
        if (hoverObject_) pending_.primaryTile = *hoverObject_;
        pending_.secondary = input_.down("secondary") && hoverTile_.has_value();
        if (hoverTile_) pending_.secondaryTile = *hoverTile_;
    }

    HudState& hs = app_.hs_;
    hs.toastAge += dt;
    for (FloatingText& f : hs.floating) f.age += dt;
    std::erase_if(hs.floating, [](const FloatingText& f) { return f.age > 1.2f; });

    int tilesAcross = app_.viewW() / iso::TILE_W + app_.viewH() / iso::TILE_H;
    // Chunks around the camera are generated ahead of time on the background thread.
    {
        PROFILE("chunk prefetch");
        int radius = tilesAcross / (2 * CHUNK_SIZE) + 2;
        game_.world().prefetch({camera, game_.player().pos}, radius);
    }

    // Chunks far from both the player and the camera are freed (unchanged ones regenerate identically).
    sinceUnload_ += dt;
    if (sinceUnload_ > 2.f) {
        sinceUnload_ = 0;
        PROFILE("chunk unload");
        game_.world().unloadFar({game_.player().pos, camera}, tilesAcross / (2 * CHUNK_SIZE) + 5);
    }

    sinceSave_ += dt;
    if (sinceSave_ > AUTOSAVE_EVERY) {
        sinceSave_ = 0;
        app_.save();
    }
}

void GameApp::PlayScene::fixedTick(float dt) {
    game_.tick(dt, pending_);
    pending_.selectSlot = -1;
    pending_.craftRecipe = -1;
    processGameEvents();
}

void GameApp::PlayScene::processGameEvents() {
    HudState& hs = app_.hs_;
    for (GameEvent& ev : game_.takeEvents()) {
        app_.playAt(ev.sound, ev.pos);
        switch (ev.type) {
        case GameEvent::Hit:
            app_.world_.notifyHit({(int)std::floor(ev.pos.x), (int)std::floor(ev.pos.y)}, app_.time());
            break;
        case GameEvent::Pickup: hs.floating.push_back({ev.pos, {}, ev.text, {150, 255, 140, 255}}); break;
        case GameEvent::Ate: hs.floating.push_back({ev.pos, {}, ev.text, {255, 200, 120, 255}}); break;
        case GameEvent::Crafted:
        case GameEvent::Message:
            if (!ev.text.empty()) {
                hs.toast = ev.text;
                hs.toastAge = 0;
            }
            break;
        default: break;
        }
    }
}

void GameApp::PlayScene::render() {
    Engine& engine = app_.engine;
    Editor& editor = app_.editor_;
    Vec2& camera = app_.camera_;
    if (app_.args.has("--bench")) {
        // Benchmark: fly over the world so new chunks keep generating, like a player exploring.
        game_.player().teleport(game_.player().pos + Vec2{1, 0.4f} * (8.f * engine.loop.frameMs() / 1000.f));
        game_.godMode = true;
    }
    if (!editor.active) {
        // Camera follows the player smoothly.
        Vec2 target = game_.player().renderPos(engine.loop.alpha());
        camera = camera + (target - camera) * std::min(1.f, engine.loop.frameMs() / 1000.f * 12.f);
        if ((target - camera).length() > 12) camera = target;
    }

    WorldRenderer::Highlight hl;
    if (editor.active && hoverTile_) {
        hl.tiles = editor.tool == Editor::Tool::Fill || editor.tool == Editor::Tool::Pick ? std::vector<Vec2i>{*hoverTile_}
                                                                                           : editor.brushTiles(*hoverTile_);
        hl.color = editor.tool == Editor::Tool::Erase ? Color{255, 90, 90, 255} : Color{120, 220, 255, 255};
    } else if (auto target = hoverObject_ ? hoverObject_ : hoverTile_) {
        bool reach = game_.inReach(*target);
        hl.tiles = {*target};
        hl.color = reach ? Color{255, 230, 90, 255} : Color{255, 90, 90, 255};
        hl.alpha = reach ? 200 : 120;
    }
    app_.world_.draw(game_, camera, app_.viewW(), app_.viewH(), app_.time(), engine.loop.alpha(), hl, true);
    for (FloatingText& f : app_.hs_.floating) f.viewPos = app_.world_.worldToView(f.worldPos);
}

void GameApp::PlayScene::renderUi() {
    Graphics& gfx = app_.gfx;
    if (!app_.editor_.active) {
        app_.hud_.draw(game_, app_.hs_, input_, app_.viewW(), app_.viewH());
        if (touch_) {
            const InventorySlot& slot = game_.player().slots[game_.player().selected];
            const ItemDef* item = slot.item != NONE ? &game_.content().item(slot.item) : nullptr;
            std::string use = !item ? "" : item->food > 0 ? "Їсти" : item->places != NONE ? "Ставити" : "";
            app_.touch_.draw(gfx, app_.viewW(), app_.viewH(), use);
        }
        return;
    }
    gfx.text(8, 8, "РЕДАКТОР  (F2 — вийти)", {120, 220, 255, 255});
    if (hoverTile_) {
        const Content& c = game_.content();
        std::string info = "x " + std::to_string(hoverTile_->x) + "  y " + std::to_string(hoverTile_->y) + "  " +
                           c.ground(game_.world().ground(hoverTile_->x, hoverTile_->y)).name;
        gfx.text(8, app_.viewH() - 14, info, {200, 200, 200, 255});
    }
}
