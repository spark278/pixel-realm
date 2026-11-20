#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "audio/audio.h"
#include "core/benchmark.h"
#include "core/command_line.h"
#include "core/event_bus.h"
#include "core/file_watcher.h"
#include "core/frame_loop.h"
#include "core/job_system.h"
#include "core/resource_report.h"
#include "core/settings.h"
#include "debug/dev_tools.h"
#include "gfx/graphics.h"
#include "gfx/render_pipeline.h"
#include "gfx/renderer.h"
#include "gfx/screenshot.h"
#include "platform/engine_events.h"
#include "platform/input.h"
#include "platform/subsystem.h"
#include "platform/window.h"
#include "script/lua_vm.h"

namespace px {

// What a game tells the engine before it starts (Application's constructor). Nothing game specific
// is written into engine/: paths, sizes and colours come from here.
struct AppConfig {
    std::string title = "Game";    // window title, header of the settings file
    std::string org = "Horielov", app = "Game";  // folder for saves and settings
    int width = 1280, height = 720;  // starting window size (SDL points)
    int tickRate = 60;             // fixed simulation steps per second
    int workerThreads = 0;         // JobSystem workers; 0: one per hardware thread minus the main one
    int targetViewHeight = 340;    // picks the starting zoom
    std::string font = "fonts/PressStart2P-Regular.ttf";  // the UI font, named "ui"
    int fontSize = 8;
    std::vector<FontDesc> fonts;  // more fonts by name: gfx.fontHandle("title"), gfx.text(..., handle)
    Color clearColor{16, 14, 22, 255};  // view background where the game draws nothing
    // Layer::LightMap passes, multiplied over the view. Off: the view is shown as drawn, without darkening.
    bool lighting = false;

    // Optional subsystems. Headless: no window, renderer, graphics, assets or dev tools; the loop
    // only runs the simulation (onUpdate, onFixedTick) at the tick rate, e.g. for a server.
    bool audio = true;
    bool devTools = true;
    bool headless = false;

    // Files under data/ the engine reads itself. The data folder is the first data/ found next to
    // the exe or above it that holds data/<dataMarker> (empty: any data/ folder).
    std::string dataMarker;
    std::string inputBindings = "config/input.lua";
    // Post chain of the shader mode, first to last (see Renderer); each .frag is compiled to <shader>.spv.
    // More effects can be added later with renderer.addPostEffect.
    std::vector<PostEffectDesc> postEffects;
    std::string glslang = "../third_party/glslang/glslang.exe";  // relative to data/; dev hot reload only
};

// Everything the engine runs, in one place: the context a game (and its parts) works with.
// Application drives it frame by frame; a game can also hand `Engine&` to its own systems.
//
// The window and the renderer are the base; everything on top of them is a Subsystem with the
// same life cycle (see subsystem.h), run in this order: assets, gfx, audio, input, dev.
//
// Command line: --shaders on|off, --bench <seconds>, --shot-ui (screenshots keep the dev UI),
//               --headless, --no-audio, --no-dev-tools (override the AppConfig switches),
//               --perf (opens the dev window on its performance tab),
//               --dev-tab <name> (opens the dev window on that tab),
//               --console "<text>" (opens the console with that text typed in: checks of the suggestions),
//               --tracy (starts the Tracy client: tools/tracy/tracy-profiler.exe connects to it; see profiler.h).
// Settings file (user folder): graphics.zoom/shaders/vsync, audio.master/sfx/music, input.<action>
// (keys the player changed), debug.tracy (true: Tracy on every start, e.g. on a phone without a
// command line). It is written at shutdown, except in --shot and --bench runs.
// Input: contexts follow the top scene (Scene::inputContext), gamepads are opened as they are
// plugged in, the dev window has a "Клавіші" tab to change keys.
// Events (engine_events.h) go out on `events`: ViewResized, RendererChanged, FilesChanged,
// ResourcesReloaded, DataReloaded, ActionPressed, BindingsChanged, GamepadChanged. Events posted
// from other threads are delivered in beginFrame.
// Overview, frame life cycle, how to add a subsystem: engine/README.md.
// Background work goes to `jobs` (job_system.h): hot reload checks, decoding, a game's own jobs.
// Drawing: `passes` lists what is drawn in every Layer of the frame (render_pipeline.h).
// Resources: sprites (assets), sounds (audio) and fonts (gfx) sit in stable slots with handles
// (resource_table.h); the performance panel shows resourceReport().
// Lua: `lua` holds the engine's tables (log, input, audio, assets, settings, gfx, engine; see
// script/engine_api.h) and runs the console unless the game handles it; installEngineApi puts the same
// tables into a game's own Lua state.
class Engine {
public:
    explicit Engine(AppConfig config);
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    // SDL, data and user folders, settings, the window, the renderer and every subsystem.
    bool init(int argc, char** argv);
    void shutdown();

    // A game's own subsystem joins the engine's life cycle after the built-in ones. Added after
    // init, it starts right away. It must stay alive until shutdown.
    void add(Subsystem& subsystem);
    // Every active subsystem re-reads its data files (the console's "reload").
    void reload();
    bool headless() const { return headless_; }

    // ---- frame steps (Application calls them in this order) ----
    // Between frames: a new renderer when the shader option changed. The game must free its own textures first.
    void recreateRenderer();
    // Input, window events (each is passed to `onEvent`), frame timing, mouse, hot reload, dev UI frame.
    void beginFrame(const std::function<void(const SDL_Event&)>& onEvent);
    // Every Layer of `passes` into its target, the view into the window, the game view screenshot.
    void render();
    void drawDevTools();  // the dev window (console, the game's tabs, performance), ImGui render
    // Memory of every subsystem, the renderer's targets and the textures nobody claimed.
    ResourceReport resourceReport() const;
    // Screenshot, present, benchmark, profiler.
    void endFrame();

    const AppConfig& config() const { return config_; }
    void quit() { running_ = false; }
    bool running() const { return running_; }
    std::string userPath(const std::string& file) const { return userDir_ + file; }
    float time() const { return loop.time(); }
    int viewW() const { return renderer.viewW(); }
    int viewH() const { return renderer.viewH(); }

    // Options that are also kept in the settings file.
    void setZoom(int zoom);
    void setShaders(bool on);  // takes effect at the start of the next frame
    void setVsync(bool on);
    void saveSettings();

    EventBus events;  // first: it outlives every subsystem that holds a pointer to it
    JobSystem jobs;   // next: whatever submits jobs is destroyed (and waits for them) before the workers stop
    CommandLine args;
    Window window;
    Renderer renderer;
    RenderPipeline passes;
    Graphics gfx;
    Assets assets;
    Audio audio;
    Input input;
    Settings settings;
    FileWatcher watcher;
    DevTools dev;
    FrameLoop loop;
    Screenshot screenshot;
    Benchmark benchmark;
    LuaVM lua;  // last: its functions use the parts above

private:
    bool enabled(const Subsystem& s) const;
    void start(Subsystem& s);
    void watchFiles();
    void checkViewSize();  // ViewResized when the view changed since the last check
    void plotCounters();   // Tracy plots of this frame
    static bool SDLCALL onAppEvent(void* user, SDL_Event* e);  // SDL event watch: AppSuspended / AppResumed

    AppConfig config_;
    std::vector<Subsystem*> subsystems_;
    std::string userDir_;
    bool headless_ = false, started_ = false;
    bool running_ = true;
    Uint64 lastTicks_ = 0;
    int swallowText_ = 0;  // frames during which typed text is ignored
    int lastViewW_ = 0, lastViewH_ = 0, lastZoom_ = 0;
};

}  // namespace px
