#include "game_app.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <sstream>

#include "core/files.h"
#include "core/log.h"
#include "script/engine_api.h"

using namespace px;

namespace {
AppConfig makeConfig() {
    AppConfig c;
    c.title = "Pixel Realm";
    c.org = "Horielov";
    c.app = "PixelRealm";
    c.dataMarker = "content";
    c.lighting = true;  // day/night and torches
    c.postEffects = {{.name = "post", .shader = "shaders/post.frag", .lightMap = true}};  // light, grading, vignette
    return c;
}
}  // namespace

GameApp::GameApp() : Application(makeConfig()), game_(engine.jobs), world_(gfx, assets), hud_(gfx, assets) {}

bool GameApp::onInit() {
    // --shot <file.png> [--shot-time 0..1]: render a fresh world for 2 s, save a screenshot, quit.
    shotFile_ = args.value("--shot");
    // Screenshot and benchmark runs are throwaway: they must never touch the player's save.
    persistent_ = shotFile_.empty() && !args.has("--bench");
    uint32_t seed = (uint32_t)std::stoul(args.value("--seed", std::to_string(std::random_device{}())));
    std::string error;
    installEngineApi(game_.lua(), engine);  // before init runs the scripts: log, input, audio, settings... in them
    if (!game_.init(seed, error)) {
        Log::error("Content failed to load: {}", error);
        return false;
    }
    savePath_ = engine.userPath("world.sav");
    hasSave_ = Files::existsAbsolute(savePath_);
    loadHeroes();
    // A normal start shows the main menu. Test and tool runs (--shot, --bench, --new, --editor,
    // --dev) go straight into the game, unless --title (or --creator) asks for the menus.
    bool direct = !args.has("--title") && !args.has("--creator") &&
                  (!shotFile_.empty() || args.has("--bench") || args.has("--new") || args.has("--editor") || args.has("--dev"));
    bool fresh = !persistent_ || args.has("--new");
    bool loaded = direct && !fresh && game_.loadFrom(savePath_);
    if (loaded) Log::info("Loaded {}", savePath_);
    else if (direct) Log::info("New world, seed {}", game_.world().seed());
    if (args.has("--shot-time")) game_.setTimeOfDay(std::stof(args.value("--shot-time")));
    // Characters are composed from layered parts; hot reload rebuilds them.
    characters_.load(assets);
    // --look <seed>: a random hero in a throwaway run (screenshots of other bodies, builds, hair).
    if (args.has("--look") && !persistent_) game_.player().appearance = characters_.random((uint32_t)std::stoul(args.value("--look")));
    // --heroes-demo N: N random heroes instead of the player's (screenshots of the heroes screen).
    if (args.has("--heroes-demo") && !persistent_) {
        heroes_ = HeroRoster{};
        for (int i = 0, n = std::stoi(args.value("--heroes-demo")); i < n && !heroes_.full(); ++i)
            heroes_.heroes.push_back(characters_.random(7u * i + 3));
    }
    applyPlayerLook();
    if (direct) enterWorld();
    // --loading: the loading screen alone, then the menu (screenshots of it).
    else if (args.has("--loading") && !args.has("--creator") && !args.has("--menu"))
        openLoading(nullptr, [this] { openTitle(); }, 4.f);
    // A normal start shows "press any key" first (--press-start: in test runs too).
    else if ((persistent_ || args.has("--press-start")) && !args.has("--creator") && !args.has("--menu") && !args.has("--heroes"))
        openPressStart();
    else openTitle();
    // --heroes: the heroes screen; --creator: the creator over it (where a made hero goes).
    if (args.has("--heroes") || args.has("--creator")) openHeroSelect();
    if (args.has("--creator")) openCreator();
    if (args.has("--menu")) {
        if (direct) openPause();
        if (args.value("--menu") == "settings") openSettings();
        if (args.value("--menu") == "controls") openSettings(), openControls();
    }
    if (args.has("--editor")) editor_.active = true;
    touch_.forced = args.has("--touch");  // the touch controls on a PC (screenshots)
    engine.passes.add("overlay", Layer::Ui, [this] { drawOverlay(); });
    dev.consoleHint = "help — список команд; Tab — доповнити; будь-який рядок Lua теж працює, напр. game.player(), settings.keys(\"input\")";
    addDevTabs();
    if (args.has("--dev")) dev.openTab(DevTools::CONSOLE);
    hs_.showHelp = !loaded && shotFile_.empty();
    applyLook();
    camera_ = game_.player().pos;
    newSeed_ = (int)game_.world().seed();
    watchGameFiles();
    return true;
}

void GameApp::onRendererLost() {
    world_.releaseGpu();
    backdrop_.releaseTextures();
}

// The scenes have already left (the game saved when its scene did).
void GameApp::onShutdown() {
    world_.releaseGpu();
    backdrop_.releaseTextures();
}

// Writes to a temp file first and keeps the previous save as .bak, so a crash or a bad
// write can never destroy the world.
void GameApp::save() {
    if (!persistent_) return;
    std::string tmp = savePath_ + ".tmp", bak = savePath_ + ".bak";
    if (!game_.saveTo(tmp)) {
        Log::error("Save failed: {}", tmp);
        return;
    }
    Files::removeAbsolute(bak);
    Files::renameAbsolute(savePath_, bak);
    if (!Files::renameAbsolute(tmp, savePath_)) Log::error("Save failed: {}", savePath_);
}

void GameApp::watchGameFiles() {
    watcher.watch("content", game_.contentFiles(), [this](auto&) {
        if (game_.reloadContent()) game_.message("Контент перезавантажено");
        else game_.message("Помилка в контенті — див. консоль");
        watchGameFiles();
    });
    watcher.watch("characters", characters_.files(), [this](auto&) {
        characters_.load(assets);
        applyPlayerLook();
        characters_.apply(assets, creator_, "preview");
        applyHeroLooks();
        watchGameFiles();
    });
    watcher.watch("scripts", game_.scriptFiles(), [this](auto&) {
        if (game_.reloadScripts()) game_.message("Скрипти перезавантажено");
        else game_.message("Помилка в скрипті — див. консоль");
        watchGameFiles();
    });
}

void GameApp::playAt(const std::string& sound, Vec2 pos) {
    if (sound.empty()) return;
    float d = (pos - camera_).length();
    float volume = std::clamp(1.f - d / 20.f, 0.f, 1.f);
    if (volume <= 0) return;
    Vec2 v = world_.worldToView(pos);
    audio.play(sound, volume, std::clamp((v.x - viewW() / 2.f) / (viewW() / 2.f), -1.f, 1.f) * 0.7f);
}

void GameApp::onUpdate(float) {
    // --exec "<console command>": run once, a second after start (automated checks, quick setups).
    if (!execDone_ && time() > 1.f && args.has("--exec")) {
        execDone_ = true;
        onCommand(args.value("--exec"));
    }
}

void GameApp::drawOverlay() {
    // --shot: save the view (whatever scene is showing) once --shot-at seconds have passed, then quit.
    if (!shotFile_.empty() && time() > std::stof(args.value("--shot-at", "2"))) {
        if (shotTaken_) {
            quit();  // the screenshot was written at the end of the previous frame
        } else {
            engine.screenshot.request(shotFile_);
            shotTaken_ = true;
        }
    }
}

void GameApp::onDevUi() {
    editor_.drawPalette(game_, assets);  // the editor keeps its own window: it is used together with the world
}

void GameApp::onCommand(const std::string& line) {
    std::istringstream in(line);
    std::string cmd;
    in >> cmd;
    if (cmd == "help") {
        Log::info("Команди клієнта: reload, regen, save, new [seed], zoom <1-8>, editor, shaders on|off, title");
        // and the scripts' own list below
    } else if (cmd == "reload") {
        game_.reloadContent();
        game_.reloadScripts();
        engine.reload();  // sprites, sounds, key bindings (and their hot reload file lists)
        watchGameFiles();
        Log::info("Усе перезавантажено");
        return;
    } else if (cmd == "regen") {
        game_.world().dropUnmodifiedChunks();
        Log::info("Незмінені чанки згенеруються заново");
        return;
    } else if (cmd == "save") {
        save();
        Log::info("Збережено: {}", savePath_);
        return;
    } else if (cmd == "new") {
        unsigned seed = 0;
        if (!(in >> seed)) seed = std::random_device{}();
        game_.newWorld(seed);
        camera_ = game_.player().pos;
        Log::info("Новий світ, seed {}", seed);
        return;
    } else if (cmd == "zoom") {
        int z = 0;
        if (in >> z) engine.setZoom(z);
        return;
    } else if (cmd == "title") {
        returnToTitle();
        return;
    } else if (cmd == "shaders") {
        std::string v;
        in >> v;
        engine.setShaders(v.empty() ? !engine.renderer.shadersRequested() : v != "off");
        return;
    } else if (cmd == "editor") {
        editor_.active = !editor_.active;
        return;
    }
    game_.runCommand(line);
}
