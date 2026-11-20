#pragma once
#include <string>
#include <vector>

namespace px {

// Events the engine sends on Engine::events (see core/event_bus.h). All of them are emitted on the
// main thread, between frames or inside Engine::beginFrame, before the game's update.

// The view (the low-resolution picture the game draws into) changed size: window resize or zoom.
struct ViewResized {
    int viewW = 0, viewH = 0;
    int zoom = 1;
};

// Engine::recreateRenderer made a new renderer (the shader option changed); the subsystems have
// rebuilt their textures. Textures the game made itself were freed in onRendererLost.
struct RendererChanged {
    bool gpu = false;  // the gpu renderer, which runs custom shaders (Renderer::isGpu)
};

// Hot reload: files of a watched group changed and that group's callback has run (for changed
// images and sound files that only started their decoding: see ResourcesReloaded).
struct FilesChanged {
    std::string group;
    std::vector<std::string> files;
};

// Files decoded in the background after a hot reload are in use now ("textures": Assets, "sounds": Audio).
// FilesChanged came a frame or a few before, when the decoding started.
struct ResourcesReloaded {
    std::string kind;
    int files = 0;
};

// Engine::reload: every subsystem re-read its data (the console's "reload").
struct DataReloaded {};

// An input action went down this frame (the same moment Input::pressed becomes true).
struct ActionPressed {
    std::string action;
};

// Keys changed: one action (the player picked a new key) or, with an empty name, all of them
// (the bindings file was read again). Help texts made with Input::describe are out of date.
struct BindingsChanged {
    std::string action;
};

// The app goes to the background (phone: home button, a call, screen off) or is back in front. A phone may
// kill a background app with no further event, so save what must survive on AppSuspended. The engine has
// already saved the settings by then. Desktop windows never send these.
struct AppSuspended {};
struct AppResumed {};

// A gamepad was plugged in or out; `count` are connected now.
struct GamepadChanged {
    std::string name;
    bool connected = false;
    int count = 0;
};

}  // namespace px
