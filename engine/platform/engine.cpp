#include "platform/engine.h"

#include <cstdlib>
#include <format>

#include "core/files.h"
#include "core/log.h"
#include "core/profiler.h"
#include "debug/input_tab.h"
#include "script/engine_api.h"

namespace px {

namespace {
// Files::Lister on SDL: unlike std::filesystem it also walks the APK assets on Android.
void listFiles(const std::string& dir, const std::string& prefix, std::vector<std::string>& out) {
    struct Walk {
        const std::string& dir;
        const std::string& prefix;
        std::vector<std::string>& out;
    } walk{dir, prefix, out};
    SDL_EnumerateDirectory(dir.c_str(), [](void* user, const char*, const char* name) {
        Walk& w = *static_cast<Walk*>(user);
        std::string path = w.dir + "/" + name, rel = w.prefix + name;
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(path.c_str(), &info)) return SDL_ENUM_CONTINUE;
        if (info.type == SDL_PATHTYPE_DIRECTORY) listFiles(path, rel + "/", w.out);
        else if (info.type == SDL_PATHTYPE_FILE) w.out.push_back(rel);
        return SDL_ENUM_CONTINUE;
    }, &walk);
}
}  // namespace

Engine::Engine(AppConfig config) : jobs(config.workerThreads), watcher(jobs), config_(std::move(config)) {
    for (Subsystem* s : std::initializer_list<Subsystem*>{&assets, &gfx, &audio, &input, &dev}) subsystems_.push_back(s);
}

bool Engine::init(int argc, char** argv) {
    args = CommandLine(argc, argv);
    headless_ = config_.headless || args.has("--headless");
    if (args.has("--no-audio")) config_.audio = false;
    if (args.has("--no-dev-tools")) config_.devTools = false;
    Log::setSink([](LogLevel level, const std::string& text) {
        SDL_LogPriority p = level == LogLevel::Error ? SDL_LOG_PRIORITY_ERROR
                            : level == LogLevel::Warn ? SDL_LOG_PRIORITY_WARN
                                                      : SDL_LOG_PRIORITY_INFO;
        SDL_LogMessage(SDL_LOG_CATEGORY_APPLICATION, p, "%s", text.c_str());
    });

    SDL_InitFlags sdl = SDL_INIT_EVENTS | (headless_ ? 0 : SDL_INIT_VIDEO | SDL_INIT_GAMEPAD) | (config_.audio ? SDL_INIT_AUDIO : 0);
    if (!SDL_Init(sdl)) {
        Log::error("SDL_Init failed: {}", SDL_GetError());
        return false;
    }

    // Data folder: next to the exe or in a parent folder (so build/ finds ../data). On Android it is
    // data/ inside the APK assets: the default relative root, which SDL resolves to the assets.
#ifndef SDL_PLATFORM_ANDROID
    const char* base = SDL_GetBasePath();
    if (auto root = Files::findDataRoot(base ? base : ".", config_.dataMarker)) Files::setRoot(*root);
    else if (auto cwd = Files::findDataRoot(".", config_.dataMarker)) Files::setRoot(*cwd);
#endif
    Files::setReader([](const std::string& path) -> std::optional<std::string> {
        size_t size = 0;
        void* data = SDL_LoadFile(path.c_str(), &size);
        if (!data) return std::nullopt;
        std::string out(static_cast<char*>(data), size);
        SDL_free(data);
        return out;
    });
    Files::setLister([](const std::string& dir) {
        std::vector<std::string> out;
        listFiles(dir, "", out);
        return out;
    });
    char* pref = SDL_GetPrefPath(config_.org.c_str(), config_.app.c_str());
    userDir_ = pref ? pref : "";
    SDL_free(pref);
    Log::info("Data: {}   User files: {}", Files::root(), userDir_);

    settings.load(userPath("settings.lua"));
    if (args.has("--bench")) benchmark.start(std::stof(args.value("--bench", "10")));
    screenshot.withDevUi = args.has("--shot-ui");
    if (args.has("--perf")) dev.openTab(DevTools::PERFORMANCE);
    if (args.has("--dev-tab")) dev.openTab(args.value("--dev-tab"));
    if (args.has("--console")) dev.setInput(args.value("--console"));
    if (args.has("--tracy") || settings.getBool("debug.tracy", false)) {
        if (Profiler::startTracy()) Log::info("Tracy: waiting for the viewer on port {}", std::getenv("TRACY_PORT") ? std::getenv("TRACY_PORT") : "8086");
        else Log::warn("Tracy: the engine was built without it (ENGINE_TRACY=OFF)");
    }
    dev.resources = [this] { return resourceReport(); };
    dev.addTab(DevTools::KEYS, [this] { drawInputTab(input); });
    loop.setTickRate(config_.tickRate);
    bool shaders = settings.getBool("graphics.shaders", false);
    if (args.has("--shaders")) shaders = args.value("--shaders") != "off";

    renderer.configure({.targetViewHeight = config_.targetViewHeight,
                        .zoom = (int)settings.getNumber("graphics.zoom", 0),
                        .clearColor = config_.clearColor,
                        .lighting = config_.lighting,
                        .postEffects = config_.postEffects,
                        .glslang = config_.glslang,
                        .uncapped = benchmark.active()});
    if (!headless_) {
        if (!window.create(config_.title, config_.width, config_.height)) return false;
        renderer.setVsync(settings.getBool("graphics.vsync", true));
        renderer.requestShaders(shaders);
        if (!renderer.create(window.sdl(), shaders)) {
            renderer.requestShaders(false);
            if (!renderer.create(window.sdl(), false)) {
                Log::error("No renderer available: {}", SDL_GetError());
                return false;
            }
        }
    }

    std::string list;
    for (Subsystem* s : subsystems_) {
        start(*s);
        list += std::format("{}{}{}", list.empty() ? "" : ", ", s->name(), s->active() ? "" : " (off)");
    }
    Log::info("Subsystems: {}{}   jobs: {} worker(s)", list, headless_ ? "   [headless]" : "", jobs.workers());
    started_ = true;
    watcher.onChanged = [this](const std::string& group, const std::vector<std::string>& files) {
        events.emit(FilesChanged{group, files});
    };
    watchFiles();
    lastViewW_ = viewW(), lastViewH_ = viewH(), lastZoom_ = renderer.zoom();  // no event for the first size
    lastTicks_ = SDL_GetTicksNS();
    installEngineApi(lua, *this);
    // App life cycle (phones). SDL asks for an event watch: on Android the thread blocks right after the event
    // is queued, before SDL_PollEvent could return it. The watch runs on this thread, inside the event pump.
    SDL_AddEventWatch(onAppEvent, this);
    return true;
}

bool SDLCALL Engine::onAppEvent(void* user, SDL_Event* e) {
    Engine& engine = *static_cast<Engine*>(user);
    if (e->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        if (!engine.args.has("--bench") && !engine.args.has("--shot")) engine.saveSettings();
        engine.events.emit(AppSuspended{});
    }
    if (e->type == SDL_EVENT_DID_ENTER_FOREGROUND) engine.events.emit(AppResumed{});
    return true;
}

void Engine::shutdown() {
    // Throwaway runs (screenshots, benchmarks) never overwrite the player's settings.
    if (!args.has("--bench") && !args.has("--shot")) saveSettings();
    SDL_RemoveEventWatch(onAppEvent, this);
    for (auto it = subsystems_.rbegin(); it != subsystems_.rend(); ++it)
        if ((*it)->active()) (*it)->shutdown(), (*it)->active_ = false;
    started_ = false;
    renderer.destroy();
    window.destroy();
    SDL_Quit();
}

void Engine::add(Subsystem& s) {
    subsystems_.push_back(&s);
    if (!started_) return;
    start(s);
    if (s.active()) s.watchFiles(watcher);
}

bool Engine::enabled(const Subsystem& s) const {
    if (headless_ && s.needsWindow()) return false;
    if (&s == &audio) return config_.audio;
    if (&s == &dev) return config_.devTools;
    return true;
}

void Engine::start(Subsystem& s) { s.active_ = enabled(s) && s.init(*this); }

void Engine::reload() {
    for (Subsystem* s : subsystems_)
        if (s->active()) s->reload();
    watchFiles();
    events.emit(DataReloaded{});
}

// Every part of the engine registers its own files and re-registers them after a reload.
void Engine::watchFiles() {
    if (!headless_) renderer.watchFiles(watcher);
    for (Subsystem* s : subsystems_)
        if (s->active()) s->watchFiles(watcher);
}

// Rebuilds everything that belongs to the renderer.
void Engine::recreateRenderer() {
    bool shaders = renderer.shadersRequested();
    Log::info("Switching renderer: shaders {}", shaders ? "on" : "off");
    for (auto it = subsystems_.rbegin(); it != subsystems_.rend(); ++it)
        if ((*it)->active()) (*it)->onRendererLost();
    renderer.destroy();

    if (!renderer.create(window.sdl(), shaders)) {
        if (shaders) {
            Log::warn("Shaders need Vulkan, which is not available here — back to the classic renderer");
            setShaders(false);
        }
        if (!renderer.create(window.sdl(), false)) {
            Log::error("No renderer available: {}", SDL_GetError());
            quit();
            return;
        }
    }
    for (Subsystem* s : subsystems_)
        if (s->active()) s->onRendererReady(*this);
    events.emit(RendererChanged{renderer.isGpu()});
    checkViewSize();
}

void Engine::checkViewSize() {
    if (headless_ || (viewW() == lastViewW_ && viewH() == lastViewH_ && renderer.zoom() == lastZoom_)) return;
    lastViewW_ = viewW(), lastViewH_ = viewH(), lastZoom_ = renderer.zoom();
    events.emit(ViewResized{lastViewW_, lastViewH_, lastZoom_});
}

void Engine::beginFrame(const std::function<void(const SDL_Event&)>& onEvent) {
    PROFILE_ZONE("begin frame");
    input.beginFrame();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        // The console key works everywhere, and neither it nor the character it types
        // (` ~ ё ' depending on the layout) reaches the console's text field.
        if (dev.active() && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && !input.capturing() && input.matches("console", e)) {
            dev.toggle();
            swallowText_ = 2;
            continue;
        }
        if (e.type == SDL_EVENT_TEXT_INPUT && swallowText_ > 0) continue;
        // Phones: the system Back button is Esc (pause, cancel, close a window).
        if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && e.key.scancode == SDL_SCANCODE_AC_BACK)
            e.key.scancode = SDL_SCANCODE_ESCAPE, e.key.key = SDLK_ESCAPE;
        dev.processEvent(e);
        if (e.type == SDL_EVENT_QUIT) quit();
        if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) renderer.updateView();
        input.setCaptured(dev.wantsKeyboard(), dev.wantsMouse());
        input.handleEvent(e);
        onEvent(e);
    }
    if (swallowText_ > 0) --swallowText_;
    checkViewSize();  // after a resize event, or a zoom change since the last frame

    Uint64 now = SDL_GetTicksNS();
    loop.beginFrame((now - lastTicks_) / 1e9f);
    lastTicks_ = now;

    if (!headless_) {
        Vec2 mouse;
        SDL_GetMouseState(&mouse.x, &mouse.y);
        input.mouseView = renderer.windowToView(mouse);
        input.mouseInView = !dev.wantsMouse() && input.mouseView.x >= 0 && input.mouseView.y >= 0 &&
                            input.mouseView.x < viewW() && input.mouseView.y < viewH();
        if (!input.touches().empty()) {
            int w = 0, h = 0;
            SDL_GetWindowSize(window.sdl(), &w, &h);
            input.mapTouches([&](Vec2 n) { return renderer.windowToView({n.x * w, n.y * h}); });
        }
    }

    watcher.poll();
    {
        PROFILE_ZONE("subsystems update");
        for (Subsystem* s : subsystems_)
            if (s->active()) s->update();
    }
    events.dispatch();
    dev.beginFrame();
}

void Engine::render() {
    if (headless_) return;
    PROFILE("render");
    renderer.beginWorld();
    passes.draw(Layer::World);
    if (config_.lighting) {
        renderer.beginLightMap();
        passes.draw(Layer::LightMap);
    }
    renderer.beginUi();
    passes.draw(Layer::Ui);
    {
        PROFILE_ZONE("composite");
        renderer.composite(time());
    }
    screenshot.capture(renderer.sdl(), Screenshot::Stage::GameView);
    if (passes.has(Layer::Debug)) {
        renderer.beginDebug();
        passes.draw(Layer::Debug);
    }
}

void Engine::drawDevTools() {
    if (!dev.active()) return;
    dev.drawCalls = gfx.drawCalls();
    dev.draw(loop.frameMs());
    dev.render(renderer.sdl());
}

ResourceReport Engine::resourceReport() const {
    ResourceReport out;
    for (const Subsystem* s : subsystems_)
        if (s->active()) s->report(out);
    int claimed = 0;
    size_t claimedBytes = 0;
    for (const ResourceReport::Line& l : out.lines)
        if (l.textures > 0) claimed += l.textures, claimedBytes += l.gpuBytes;
    if (!headless_) {
        int targets = 0;
        size_t bytes = renderer.targetBytes(&targets);
        out.add("Цілі рендера", targets, 0, bytes);
        out.add("Інші текстури", Texture::liveCount() - claimed, 0, Texture::liveBytes() - claimedBytes,
                Texture::liveCount() - claimed);
    }
    return out;
}

void Engine::endFrame() {
    if (!headless_) {
        screenshot.capture(renderer.sdl(), Screenshot::Stage::DevUi);
        PROFILE("present");
        renderer.present();
    } else if (!benchmark.active()) {
        // No vsync to wait for: sleep until the next simulation step is due.
        Uint64 next = lastTicks_ + (Uint64)(loop.step() * 1e9);
        Uint64 now = SDL_GetTicksNS();
        if (now < next) SDL_DelayNS(next - now);
    }
    if (benchmark.frame(time(), loop.frameMs(), renderer.name())) quit();
    gfx.endFrame();
    if (Profiler::tracyOn()) plotCounters();
    Profiler::endFrame();
}

// Tracy's plots, one value per frame: what the performance tab shows, as graphs under the timeline.
void Engine::plotCounters() {
    Profiler::plot("frame ms", loop.frameMs());
    JobSystem::Stats j = jobs.stats();
    Profiler::plot("jobs queued", j.queued);
    Profiler::plot("jobs running", j.running);
    if (headless_) return;
    Profiler::plot("draw calls", gfx.drawCalls());
    Profiler::plot("textures", Texture::liveCount());
    Profiler::plotBytes("texture memory", (double)Texture::liveBytes());
}

void Engine::setZoom(int zoom) {
    renderer.setZoom(zoom);
    settings.set("graphics.zoom", (double)renderer.zoom());
}

void Engine::setShaders(bool on) {
    renderer.requestShaders(on);
    settings.set("graphics.shaders", on);
}

void Engine::setVsync(bool on) {
    renderer.setVsync(on);
    settings.set("graphics.vsync", on);
}

void Engine::saveSettings() {
    for (Subsystem* s : subsystems_)
        if (s->active()) s->saveSettings(settings);
    if (!settings.save(userPath("settings.lua"), config_.title)) Log::warn("Cannot save settings");
}

}  // namespace px
