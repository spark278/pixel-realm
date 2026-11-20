#pragma once

namespace px {

class Engine;
class FileWatcher;
class Settings;
struct ResourceReport;

// A part of the engine with a life cycle (Graphics, Assets, Audio, Input, DevTools; a game can
// add its own with Engine::add). The engine drives every subsystem the same way, in the order
// they were added:
//   init            forward, after the window and the renderer exist; false: the subsystem stays off
//   watchFiles      after init and whenever it changed its own file list (hot reload)
//   onRendererLost  backward, before the renderer is replaced: free every texture made with it
//   onRendererReady forward, with the new renderer: rebuild them
//   update          every frame, early in Engine::beginFrame: results of background work (decoding)
//   saveSettings    when the engine writes the settings file
//   report          what it holds in memory, for the performance panel
//   shutdown        backward
// Subsystems that need a window are skipped in headless mode; AppConfig turns optional ones off.
class Subsystem {
public:
    virtual ~Subsystem() = default;

    virtual const char* name() const = 0;
    virtual bool needsWindow() const { return false; }

    virtual bool init(Engine&) { return true; }
    virtual void shutdown() {}
    virtual void onRendererLost() {}
    virtual void onRendererReady(Engine&) {}
    // Registers the subsystem's data files; their callbacks reload them and call watchFiles again.
    virtual void watchFiles(FileWatcher&) {}
    // Re-reads every data file of the subsystem (what hot reload does for a changed file).
    virtual void reload() {}
    // Main thread, once per frame: applies what background jobs finished (e.g. a reloaded image).
    virtual void update() {}
    virtual void saveSettings(Settings&) {}
    virtual void report(ResourceReport&) const {}

    // Initialized and not turned off: an inactive subsystem ignores calls (no sound, no dev UI).
    bool active() const { return active_; }

private:
    friend class Engine;
    bool active_ = false;
};

}  // namespace px
