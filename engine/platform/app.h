#pragma once
#include "platform/engine.h"
#include "platform/scene.h"

namespace px {

// Base class of a game: runs the Engine frame by frame and calls the on* hooks.
// Everything else (window, renderer, assets, audio, input, settings...) lives in `engine`;
// the references below are shortcuts to the parts games use all the time.
//
// Frame:  events -> onUpdate(dt) -> onFixedTick(step) x N
//         -> engine.passes, layer by layer (render_pipeline.h):
//              World     world into the view texture (low resolution)
//              LightMap  light map (ambient + lights), multiplied over the view (if config.lighting)
//              Ui        HUD/menus, never darkened by lighting
//            -> view scaled to the window (through the post chain if active)
//              Debug     over the window at full resolution
//         -> onDevUi() (ImGui) -> present.
// Scenes: a game made of screens pushes them on `scenes` (see scene.h). The update steps first run
// the scenes (update, fixedTick), then the on* hook, which is left for what concerns the whole game
// (global keys). Drawing: the scenes are the passes "scenes.world", "scenes.lights" and "scenes.ui";
// what a game draws outside its scenes (an overlay over every scene) is its own pass, added in onInit.
// Queued scene changes are applied before the update and before the render; the scenes leave
// (onExit) before onShutdown. See Renderer for the two kinds of renderer ("graphics.shaders" setting).
// Headless (AppConfig::headless, --headless): only events, onUpdate and onFixedTick run.
// Without dev tools (AppConfig::devTools, --no-dev-tools) onDevUi is never called.
class Application {
public:
    explicit Application(AppConfig config) : engine(std::move(config)) {}
    virtual ~Application() = default;
    int run(int argc, char** argv);

protected:
    // After Engine::init (every subsystem is up): push the first scene, add passes, take handles.
    // False quits before the first frame.
    virtual bool onInit() { return true; }
    // After the scenes have left and before the engine shuts down (subsystems still work).
    virtual void onShutdown() {}
    // Every SDL event of the frame, after Input and the dev tools have seen it.
    virtual void onEvent(const SDL_Event&) {}
    // Once per frame with the real frame time, after the scenes' update.
    virtual void onUpdate(float) {}
    // 0..N times per frame with the fixed step (AppConfig::tickRate), after the scenes' fixedTick.
    virtual void onFixedTick(float) {}
    // The renderer is about to be replaced: free every px::Texture the game created itself.
    // (A game part with its own life cycle can instead be a Subsystem added with engine.add.)
    // Scenes are told first (Scene::onRendererLost).
    virtual void onRendererLost() {}
    // ImGui windows of the game's own (dev.addTab is usually enough); only when dev tools are on.
    virtual void onDevUi() {}
    // A line typed in the console. Without an override it is Lua in engine.lua (log, input, audio...).
    virtual void onCommand(const std::string& line) { engine.lua.runConsole(line); }

    void quit() { engine.quit(); }
    float time() const { return engine.time(); }
    int viewW() const { return engine.viewW(); }
    int viewH() const { return engine.viewH(); }

    Engine engine;
    SceneStack scenes;
    const CommandLine& args = engine.args;
    Graphics& gfx = engine.gfx;
    Assets& assets = engine.assets;
    Audio& audio = engine.audio;
    Input& input = engine.input;
    Settings& settings = engine.settings;
    FileWatcher& watcher = engine.watcher;
    DevTools& dev = engine.dev;
};

}  // namespace px
