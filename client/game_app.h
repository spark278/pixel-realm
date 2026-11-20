#pragma once
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "character_art.h"
#include "editor.h"
#include "game.h"
#include "heroes.h"
#include "hud.h"
#include "menu_backdrop.h"
#include "menu_style.h"
#include "platform/app.h"
#include "touch_controls.h"
#include "world_renderer.h"

// The Pixel Realm client: connects the engine (Application) with the simulation (Game).
//
// Screens are scenes on the engine's scene stack (nested classes, so they share the client's state):
//   LoadingScene (loading_screen.cpp)    a tip on black   -> PlayScene (after the creator)
//   PressStartScene (title_screen.cpp)   "press any key" -> TitleScene (it lies under it from the start)
//   TitleScene (title_screen.cpp)        main menu        -> HeroSelectScene, SettingsScene
//   HeroSelectScene (hero_select.cpp)    the heroes on a carousel -> CreatorScene, ConfirmScene overlay, PlayScene
//   CreatorScene (character_creator.cpp) new hero         -> back to HeroSelectScene
//   PlayScene (play_scene.cpp)           the world, HUD, editor -> PauseScene overlay -> SettingsScene
//   SettingsScene (menu.cpp)             options          -> ControlsScene (controls_scene.cpp): the keys
// Uniforms of data/shaders/post.frag, the "post" effect (std140 layout: keep in sync with the shader).
struct PostLook {
    float resolution[2] = {640, 360};  // filled by the engine
    float time = 0;                    // filled by the engine
    float vignette = 0.35f;   // 0 = off
    float saturation = 1.1f;  // 1 = unchanged
    float contrast = 1.05f;   // 1 = unchanged
    float lightBoost = 1.15f; // brightness of lit areas
    float useLight = 1;       // 1 = multiply by the light map
};

class GameApp : public px::Application {
public:
    GameApp();

    // A tip of the loading screen (data/text/loading_tips.lua).
    struct LoadingTip {
        std::string icon, title, text;
    };

protected:
    bool onInit() override;
    void onShutdown() override;
    void onUpdate(float dt) override;
    void onRendererLost() override;
    void onDevUi() override;
    void onCommand(const std::string& line) override;

private:
    class LoadingScene;
    class PressStartScene;
    class TitleScene;
    class ConfirmScene;
    class HeroSelectScene;
    class CreatorScene;
    class PlayScene;
    class PauseScene;
    class SettingsScene;
    class ControlsScene;

    void playAt(const std::string& sound, px::Vec2 worldPos);
    void watchGameFiles();
    void save();
    void applyPlayerLook() { characters_.apply(assets, game_.player().appearance, "player"); }

    // Scene changes (each is defined next to its scene).
    // loading_screen.cpp: the stack becomes just the loading screen; `work` runs once it shows,
    // `next` when at least `minTime` seconds have passed (or the player skipped the wait).
    void openLoading(std::function<void()> work, std::function<void()> next, float minTime);
    void openTitle();                 // title_screen.cpp: the stack becomes just the main menu
    void openPressStart();            // title_screen.cpp: the main menu under "press any key" (a normal start)
    void openHeroSelect();            // hero_select.cpp: the heroes over the main menu
    // title_screen.cpp: a yes/no question over the current scene.
    void openConfirm(std::string question, std::string note, std::function<void()> yes);
    void openCreator();               // character_creator.cpp
    // play_scene.cpp: prepareGame and enterWorld (a new world: via the loading screen). `hero` plays
    // (in a loaded world too); without it the saved hero does.
    void startGame(bool resume, std::optional<Appearance> hero = std::nullopt);
    void prepareGame(bool resume, const std::optional<Appearance>& hero);  // load the save or make a new world
    void enterWorld();                // play_scene.cpp: the stack becomes just the game
    void returnToTitle() { openTitle(); }  // the game saves when its scene leaves
    void openPause();                 // menu.cpp
    void openSettings();              // menu.cpp
    void openControls();              // controls_scene.cpp: Settings -> Controls (key changes)
    void applyLook();                 // menu.cpp: post-processing look from settings
    // character_creator.cpp: the tavern backdrop, the art pixel under the hero's feet at `feetView`.
    void drawTavern(float shade, px::Vec2 feetView);
    // hero_select.cpp: the roster (heroes.txt) and the heroes' sprites "hero<i>_<view>".
    void loadHeroes();
    void saveHeroes();
    void applyHeroLooks();
    void addHero(const Appearance& look);
    void drawOverlay();               // the "overlay" pass: over every scene, after scenes.ui

    // dev_panels.cpp: tabs of the dev window (the console key) and the console's suggestions
    void addDevTabs();
    std::vector<px::ConsoleSuggestion> complete(const std::string& line);
    void drawPlayerPanel();
    void drawWorldPanel();
    void drawContentPanel();
    void drawSpritesPanel();
    void drawAudioPanel();

    Game game_;
    WorldRenderer world_;
    Hud hud_;
    Editor editor_;
    TouchControls touch_;  // phones: joystick and buttons over the game
    MenuStyle style_{engine};
    MenuBackdrop backdrop_{engine};
    CharacterArt characters_;
    Appearance creator_;  // the hero being made in the creator
    HeroRoster heroes_;
    std::string heroesPath_;
    bool hasSave_ = false;
    std::vector<LoadingTip> tips_;  // read again each time the loading screen opens
    int lastTip_ = -1;
    PostLook look_;
    HudState hs_;
    px::Vec2 camera_;
    std::string savePath_, shotFile_;
    bool shotTaken_ = false;
    bool execDone_ = false;
    bool persistent_ = true;  // false for --shot / --bench runs

    char spriteFilter_[64] = {};
    int newSeed_ = 0;
};
