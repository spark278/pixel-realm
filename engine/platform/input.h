#pragma once
#include <SDL3/SDL.h>

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/math.h"
#include "platform/subsystem.h"

namespace px {

class EventBus;
class Settings;

// Named actions instead of raw keys. Bindings live in data/config/input.lua:
//   bind("move_up", "W", "Up", "LStickUp")   bind("primary", "MouseLeft")   bind("slot_next", "WheelDown")
//   label("move_up", "Вгору")                 -- the name a key settings screen shows
// Key names are SDL scancode names ("Space", "Left Shift", "F5", "Keypad +").
// Keys are physical, so they work the same on any keyboard layout (English, Ukrainian...).
// Mouse: MouseLeft, MouseRight, MouseMiddle, WheelUp, WheelDown. Touch: any finger on the screen.
// Gamepad (any connected one): PadA PadB PadX PadY PadBack PadGuide PadStart PadLB PadRB
//   PadLeftStick PadRightStick PadUp PadDown PadLeft PadRight, analog: LStickUp/Down/Left/Right,
//   RStickUp/Down/Left/Right, PadLT, PadRT (value() gives 0..1; down/pressed past half way).
//
// Contexts: actions bound after context("game") only work while that context is active;
// context("editor", "game") also keeps everything of "game" working. Actions bound before any
// context() (or after context()) work everywhere. The same key may do different things in
// contexts that are never active together (W: menu_up in "menu", move_up in "game").
// Scenes pick the context (Scene::inputContext), or a game calls setContext.
//   global("console", "editor")  -- these fire even while a dev tools window has keyboard focus
//
// Players can change the keys (capture, setKeys); the changes are kept in the settings file as
// ["input.<action>"] = "W, Up" (only actions that differ from the bindings file).
// The bindings file comes from AppConfig::inputBindings. Every press is also an ActionPressed
// event on Engine::events, a key change is BindingsChanged, a gamepad coming or going GamepadChanged.
class Input : public Subsystem {
public:
    enum class Device { KeyboardMouse, Gamepad, Touch };
    struct Action {
        std::string name, label, context;
        std::vector<std::string> keys;      // as used now
        std::vector<std::string> defaults;  // from the bindings file
        bool changed() const { return keys != defaults; }
    };
    struct Touch {
        uint64_t id = 0;
        Vec2 pos;   // view pixels, set by the engine
        Vec2 norm;  // 0..1 across the window
        bool began = false, ended = false;  // this frame; an ended touch is gone next frame
    };

    const char* name() const override { return "input"; }
    bool init(Engine& engine) override;
    void shutdown() override;
    void watchFiles(FileWatcher& watcher) override;
    void reload() override { loadBindings(); }
    void saveSettings(Settings& settings) override;

    void setBindingsFile(std::string rel) { bindingsFile_ = std::move(rel); }
    void setEvents(EventBus* events) { events_ = events; }  // init does it; null: no events
    const std::string& bindingsFile() const { return bindingsFile_; }
    bool loadBindings();  // (re)reads the bindings file; the player's changes stay on top
    // The player's key changes from the settings file (init does it).
    void loadSettings(const Settings& settings);

    // ---- engine side (Engine::beginFrame) ----
    void beginFrame();  // forgets this frame's presses, wheel, typed text and ended touches
    void handleEvent(const SDL_Event& e);
    // While ImGui has focus the game must not react to the keyboard / mouse.
    void setCaptured(bool keyboard, bool mouse) { kbCaptured_ = keyboard, mouseCaptured_ = mouse; }

    // ---- contexts ----
    void setContext(std::string_view context);  // "": only the actions that work everywhere
    const std::string& context() const { return context_; }
    bool active(std::string_view action) const;  // its context is the current one or a parent of it

    // ---- state (false / 0 for actions whose context is not active) ----
    bool down(std::string_view action) const;
    bool pressed(std::string_view action) const;  // went down this frame
    float value(std::string_view action) const;   // 0..1: analog sticks and triggers; keys and buttons 0 or 1
    bool ctrlDown() const;  // either Ctrl key, for shortcuts like Ctrl+Z
    // True if this event is a key/button press bound to `action` (used to swallow hotkeys).
    bool matches(std::string_view action, const SDL_Event& e) const;
    // "W / Up", for help texts: the keys of the device used last (all keys if it has none).
    std::string describe(std::string_view action) const;
    std::string describe(std::string_view action, Device device) const;
    Device lastDevice() const { return lastDevice_; }
    int gamepads() const { return (int)pads_.size(); }
    const std::vector<Touch>& touches() const { return touches_; }
    void mapTouches(const std::function<Vec2(Vec2)>& normToView);  // the engine fills Touch::pos

    // ---- changing keys (a key settings screen) ----
    const std::vector<Action>& actions() const { return actions_; }  // in the order of the bindings file
    const Action* action(std::string_view name) const;
    // The keys of `action` for one device; `index` picks one of them (the key settings show two
    // keyboard / mouse columns and one gamepad column).
    std::vector<std::string> keys(std::string_view action, Device device) const;
    // The next key, mouse button or gamepad input of `device` becomes key `index` of that device
    // for `action` (past the end: added). Escape cancels, Backspace removes that key instead.
    // Meanwhile no action fires. The same key
    // is taken away from the actions it could clash with (same context, a parent or a child).
    void capture(std::string_view action, Device device, int index);
    void cancelCapture() { capturing_.clear(); }
    bool capturing() const { return !capturing_.empty(); }
    bool capturing(std::string_view action) const { return capturing_ == action; }
    bool setKeys(std::string_view action, std::vector<std::string> keys);  // false: unknown action or key
    void removeKey(std::string_view action, Device device, int index);
    void resetKeys(std::string_view action);  // back to the bindings file
    void resetAll();
    // Other actions bound to `key` that can be active together with `action`.
    std::vector<std::string> clashes(std::string_view action, std::string_view key) const;
    static bool validKey(std::string_view key);
    static Device deviceOf(std::string_view key);

    const std::map<std::string, std::vector<std::string>, std::less<>>& bindingNames() const { return names_; }

    Vec2 mouseView;  // mouse in view pixels, set by the engine
    bool mouseInView = false;
    bool mouseClicked = false;  // left button went down this frame (not over dev tools)
    // Any key, mouse button or gamepad button went down this frame (not a repeat, not captured):
    // "press any key" screens.
    bool anyPressed = false;
    float wheel = 0;            // wheel turned this frame (up > 0), e.g. to scroll a list
    // Text typed this frame (UTF-8) and Backspace presses; only filled while text input is on
    // (Window::setTextInput), e.g. for a name field.
    std::string typed;
    int backspaces = 0;
    bool enterPressed = false;
    float deadzone = 0.25f;  // of the sticks; values above it are rescaled to 0..1

private:
    enum class Kind { Key, Mouse, Wheel, Touch, PadButton, PadAxis };
    struct Binding {
        Kind kind;
        int code;      // scancode, mouse button, wheel direction (+1 up / -1 down), gamepad button or axis
        int sign = 1;  // axis direction
    };
    struct Pad {
        SDL_Gamepad* handle = nullptr;
        bool buttons[SDL_GAMEPAD_BUTTON_COUNT] = {};
        float axes[SDL_GAMEPAD_AXIS_COUNT] = {};  // -1..1 (triggers 0..1)
    };
    static bool parse(std::string_view key, Binding& out);
    void rebuild(const std::string& action);  // bindings_ / names_ from actions_
    bool bindingDown(const Binding& b) const;
    float bindingValue(const Binding& b) const;
    float axisValue(float raw, int sign) const;
    void fire(Kind kind, int code, int sign = 1);
    void captured(const std::string& key, Device device);
    bool related(std::string_view contextA, std::string_view contextB) const;  // can be active together
    void changed(const std::string& action);

    std::vector<Action> actions_;
    std::map<std::string, std::vector<Binding>, std::less<>> bindings_;
    std::map<std::string, std::vector<std::string>, std::less<>> names_;
    std::map<std::string, std::string, std::less<>> contextOf_, parents_;
    std::map<std::string, std::vector<std::string>, std::less<>> overrides_;  // the player's keys
    std::set<std::string, std::less<>> pressed_;
    std::set<std::string, std::less<>> global_;
    std::set<std::string, std::less<>> activeContexts_{""};
    std::string context_;
    std::string capturing_;
    Device captureDevice_ = Device::KeyboardMouse;
    int captureIndex_ = 0;
    std::map<SDL_JoystickID, Pad> pads_;
    std::vector<Touch> touches_;
    Device lastDevice_ = Device::KeyboardMouse;
    bool kbCaptured_ = false, mouseCaptured_ = false;
    EventBus* events_ = nullptr;
    std::string bindingsFile_ = "config/input.lua";
};

}  // namespace px
