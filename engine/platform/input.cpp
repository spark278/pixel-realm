#include "platform/input.h"

#include <algorithm>
#include <format>

#include "core/event_bus.h"
#include "core/file_watcher.h"
#include "core/log.h"
#include "core/settings.h"
#include "platform/engine.h"
#include "platform/engine_events.h"
#include "script/lua_vm.h"

namespace px {

namespace {
// Names that are not SDL scancode names. Pad buttons use SDL's positional names: PadA is the
// bottom face button (A on Xbox, cross on PlayStation).
struct Named {
    const char* name;
    int kind;  // Input::Kind
    int code, sign;
};
enum { KEY, MOUSE, WHEEL, TOUCH, PAD_BUTTON, PAD_AXIS };  // the order of Input::Kind
constexpr Named NAMED[] = {
    {"MouseLeft", MOUSE, SDL_BUTTON_LEFT, 1},
    {"MouseRight", MOUSE, SDL_BUTTON_RIGHT, 1},
    {"MouseMiddle", MOUSE, SDL_BUTTON_MIDDLE, 1},
    {"WheelUp", WHEEL, 1, 1},
    {"WheelDown", WHEEL, -1, 1},
    {"Touch", TOUCH, 0, 1},
    {"PadA", PAD_BUTTON, SDL_GAMEPAD_BUTTON_SOUTH, 1},
    {"PadB", PAD_BUTTON, SDL_GAMEPAD_BUTTON_EAST, 1},
    {"PadX", PAD_BUTTON, SDL_GAMEPAD_BUTTON_WEST, 1},
    {"PadY", PAD_BUTTON, SDL_GAMEPAD_BUTTON_NORTH, 1},
    {"PadBack", PAD_BUTTON, SDL_GAMEPAD_BUTTON_BACK, 1},
    {"PadGuide", PAD_BUTTON, SDL_GAMEPAD_BUTTON_GUIDE, 1},
    {"PadStart", PAD_BUTTON, SDL_GAMEPAD_BUTTON_START, 1},
    {"PadLeftStick", PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_STICK, 1},
    {"PadRightStick", PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_STICK, 1},
    {"PadLB", PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 1},
    {"PadRB", PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 1},
    {"PadUp", PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_UP, 1},
    {"PadDown", PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_DOWN, 1},
    {"PadLeft", PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_LEFT, 1},
    {"PadRight", PAD_BUTTON, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 1},
    {"LStickLeft", PAD_AXIS, SDL_GAMEPAD_AXIS_LEFTX, -1},
    {"LStickRight", PAD_AXIS, SDL_GAMEPAD_AXIS_LEFTX, 1},
    {"LStickUp", PAD_AXIS, SDL_GAMEPAD_AXIS_LEFTY, -1},
    {"LStickDown", PAD_AXIS, SDL_GAMEPAD_AXIS_LEFTY, 1},
    {"RStickLeft", PAD_AXIS, SDL_GAMEPAD_AXIS_RIGHTX, -1},
    {"RStickRight", PAD_AXIS, SDL_GAMEPAD_AXIS_RIGHTX, 1},
    {"RStickUp", PAD_AXIS, SDL_GAMEPAD_AXIS_RIGHTY, -1},
    {"RStickDown", PAD_AXIS, SDL_GAMEPAD_AXIS_RIGHTY, 1},
    {"PadLT", PAD_AXIS, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 1},
    {"PadRT", PAD_AXIS, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1},
};

const char* nameOf(int kind, int code, int sign = 1) {
    for (const Named& n : NAMED)
        if (n.kind == kind && n.code == code && n.sign == sign) return n.name;
    return nullptr;
}

// Settings keep the keys as "W, Up". No key name contains ", " or starts with a space, so the
// first ", " always ends a name (the comma key itself: ",, W").
std::vector<std::string> splitKeys(const std::string& s) {
    std::vector<std::string> out;
    if (s.empty()) return out;
    for (size_t start = 0;;) {
        size_t p = s.find(", ", start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos) return out;
        start = p + 2;
    }
}

std::string joinKeys(const std::vector<std::string>& keys) {
    std::string out;
    for (const std::string& k : keys) out += (out.empty() ? "" : ", ") + k;
    return out;
}

// A global table of string keys and string values.
std::map<std::string, std::string> stringMap(lua_State* L, const char* global) {
    std::map<std::string, std::string> out;
    lua_getglobal(L, global);
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) out[lua_tostring(L, -2)] = lua_tostring(L, -1);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return out;
}

constexpr float PRESS = 0.5f;  // an analog input counts as down past this
}  // namespace

bool Input::init(Engine& engine) {
    setBindingsFile(engine.config().inputBindings);
    setEvents(&engine.events);
    loadSettings(engine.settings);
    loadBindings();  // a broken file is reported; the game still runs and hot reload can fix it
    return true;
}

void Input::shutdown() {
    for (auto& [id, pad] : pads_)
        if (pad.handle) SDL_CloseGamepad(pad.handle);
    pads_.clear();
}

void Input::watchFiles(FileWatcher& watcher) {
    watcher.watch("input", {bindingsFile_}, [this](auto&) { loadBindings(); });
}

bool Input::parse(std::string_view key, Binding& out) {
    for (const Named& n : NAMED)
        if (key == n.name) {
            out = {Kind(n.kind), n.code, n.sign};
            return true;
        }
    SDL_Scancode sc = SDL_GetScancodeFromName(std::string(key).c_str());
    if (sc == SDL_SCANCODE_UNKNOWN) return false;
    out = {Kind::Key, sc, 1};
    return true;
}

bool Input::validKey(std::string_view key) {
    Binding b{};
    return parse(key, b);
}

Input::Device Input::deviceOf(std::string_view key) {
    Binding b{};
    if (!parse(key, b)) return Device::KeyboardMouse;
    if (b.kind == Kind::PadButton || b.kind == Kind::PadAxis) return Device::Gamepad;
    if (b.kind == Kind::Touch) return Device::Touch;
    return Device::KeyboardMouse;
}

bool Input::loadBindings() {
    LuaVM vm;
    lua_State* L = vm.L();
    vm.runString(R"lua(
__bindings, __global, __labels, __parents, __context = {}, {}, {}, {}, ""
function bind(action, ...) __bindings[#__bindings + 1] = { action = action, context = __context, keys = { ... } } end
function global(...) for _, a in ipairs({ ... }) do __global[#__global + 1] = a end end
function label(action, text) __labels[action] = text end
function context(name, parent)
    __context = name or ""
    if name and parent then __parents[name] = parent end
end
)lua", "=input prelude");
    if (!vm.runFile(bindingsFile_)) return false;

    std::vector<Action> actions;
    global_.clear();
    parents_.clear();
    lua_getglobal(L, "__global");
    for (int i = 1; i <= (int)lua_rawlen(L, -1); ++i) {
        lua_rawgeti(L, -1, i);
        if (lua_type(L, -1) == LUA_TSTRING) global_.insert(lua_tostring(L, -1));
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    for (auto& [name, parent] : stringMap(L, "__parents")) parents_[name] = parent;
    lua_getglobal(L, "__bindings");
    int n = (int)lua_rawlen(L, -1);
    for (int i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        int t = lua_gettop(L);
        std::string name = lua::str(L, t, "action");
        auto it = std::find_if(actions.begin(), actions.end(), [&](const Action& a) { return a.name == name; });
        if (it == actions.end()) {
            actions.push_back({name, name, lua::str(L, t, "context"), {}, {}});
            it = actions.end() - 1;
        }
        for (const std::string& key : lua::strings(L, t, "keys")) {
            if (!validKey(key)) Log::warn("Input: unknown key '{}' for action '{}'", key, name);
            else if (std::find(it->defaults.begin(), it->defaults.end(), key) == it->defaults.end()) it->defaults.push_back(key);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    for (auto& [name, text] : stringMap(L, "__labels"))
        for (Action& a : actions)
            if (a.name == name) a.label = text;

    actions_ = std::move(actions);
    bindings_.clear();
    names_.clear();
    contextOf_.clear();
    int changedCount = 0;
    for (Action& a : actions_) {
        a.keys = a.defaults;
        if (auto o = overrides_.find(a.name); o != overrides_.end()) {
            a.keys.clear();
            for (const std::string& key : o->second)
                if (validKey(key)) a.keys.push_back(key);
            changedCount += a.changed();
        }
        contextOf_[a.name] = a.context;
        rebuild(a.name);
    }
    setContext(std::string(context_));  // the parents may have changed
    Log::info("Input: {} actions bound{}", actions_.size(),
              changedCount ? std::format(", {} changed by the player", changedCount) : "");
    if (events_) events_->emit(BindingsChanged{});
    return true;
}

void Input::loadSettings(const Settings& settings) {
    overrides_.clear();
    for (const std::string& key : settings.keys("input."))
        overrides_[key.substr(6)] = splitKeys(settings.getString(key, ""));
}

void Input::saveSettings(Settings& settings) {
    for (const Action& a : actions_) {
        if (a.changed()) settings.set("input." + a.name, joinKeys(a.keys));
        else settings.erase("input." + a.name);
    }
}

void Input::rebuild(const std::string& name) {
    const Action* a = action(name);
    if (!a) return;
    auto& list = bindings_[name];
    list.clear();
    for (const std::string& key : a->keys) {
        Binding b{};
        if (parse(key, b)) list.push_back(b);
    }
    names_[name] = a->keys;
}

// ---- contexts ----

void Input::setContext(std::string_view context) {
    context_ = context;
    activeContexts_ = {"", context_};
    std::string c = context_;
    for (int depth = 0; depth < 16; ++depth) {  // a loop of parents ends here
        auto it = parents_.find(c);
        if (it == parents_.end()) break;
        c = it->second;
        activeContexts_.insert(c);
    }
}

bool Input::active(std::string_view action) const {
    auto it = contextOf_.find(action);
    return it != contextOf_.end() && activeContexts_.count(it->second);
}

bool Input::related(std::string_view a, std::string_view b) const {
    if (a.empty() || b.empty() || a == b) return true;
    auto reaches = [&](std::string c, std::string_view target) {
        for (int depth = 0; depth < 16; ++depth) {
            auto it = parents_.find(c);
            if (it == parents_.end()) return false;
            c = it->second;
            if (c == target) return true;
        }
        return false;
    };
    return reaches(std::string(a), b) || reaches(std::string(b), a);
}

// ---- events ----

void Input::beginFrame() {
    pressed_.clear();
    mouseClicked = false;
    anyPressed = false;
    typed.clear();
    backspaces = 0;
    enterPressed = false;
    wheel = 0;
    std::erase_if(touches_, [](const Touch& t) { return t.ended; });
    for (Touch& t : touches_) t.began = false;
}

void Input::fire(Kind kind, int code, int sign) {
    bool onlyGlobal = kind == Kind::Key && kbCaptured_;
    for (auto& [action, list] : bindings_)
        for (const Binding& b : list)
            if (b.kind == kind && b.code == code && b.sign == sign && (!onlyGlobal || global_.count(action)) &&
                pressed_.insert(action).second && events_ && active(action))
                events_->emit(ActionPressed{action});
}

void Input::handleEvent(const SDL_Event& e) {
    bool capture = !capturing_.empty();
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        lastDevice_ = Device::KeyboardMouse;
        if (capture) {
            if (e.key.repeat) break;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) cancelCapture();
            else if (e.key.scancode == SDL_SCANCODE_BACKSPACE) {
                removeKey(std::string(capturing_), captureDevice_, captureIndex_);
                cancelCapture();
            }
            else captured(SDL_GetScancodeName(e.key.scancode), Device::KeyboardMouse);
            break;
        }
        if (!e.key.repeat) fire(Kind::Key, e.key.scancode);
        if (!e.key.repeat && !kbCaptured_) anyPressed = true;
        if (!kbCaptured_ && e.key.scancode == SDL_SCANCODE_BACKSPACE) ++backspaces;  // repeats too
        if (!kbCaptured_ && (e.key.scancode == SDL_SCANCODE_RETURN || e.key.scancode == SDL_SCANCODE_KP_ENTER))
            enterPressed = true;
        break;
    case SDL_EVENT_TEXT_INPUT:
        if (!kbCaptured_ && !capture) typed += e.text.text;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (mouseCaptured_) break;
        // A tap also arrives as a left click (SDL makes mouse events from touches).
        if (e.button.which != SDL_TOUCH_MOUSEID) lastDevice_ = Device::KeyboardMouse;
        if (capture) {
            if (const char* n = e.button.which != SDL_TOUCH_MOUSEID ? nameOf(MOUSE, e.button.button) : nullptr)
                captured(n, Device::KeyboardMouse);
            break;
        }
        fire(Kind::Mouse, e.button.button);
        if (e.button.button == SDL_BUTTON_LEFT) mouseClicked = true;
        anyPressed = true;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        if (mouseCaptured_ || e.wheel.y == 0) break;
        lastDevice_ = Device::KeyboardMouse;
        wheel += e.wheel.y;
        if (capture) captured(nameOf(WHEEL, e.wheel.y > 0 ? 1 : -1), Device::KeyboardMouse);
        else fire(Kind::Wheel, e.wheel.y > 0 ? 1 : -1);
        break;

    case SDL_EVENT_GAMEPAD_ADDED: {
        if (pads_.count(e.gdevice.which)) break;
        Pad& pad = pads_[e.gdevice.which];
        pad.handle = SDL_OpenGamepad(e.gdevice.which);
        std::string name = pad.handle && SDL_GetGamepadName(pad.handle) ? SDL_GetGamepadName(pad.handle) : "gamepad";
        Log::info("Input: {} connected ({} in all)", name, pads_.size());
        if (events_) events_->emit(GamepadChanged{name, true, (int)pads_.size()});
        break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
        auto it = pads_.find(e.gdevice.which);
        if (it == pads_.end()) break;
        std::string name = it->second.handle && SDL_GetGamepadName(it->second.handle) ? SDL_GetGamepadName(it->second.handle) : "gamepad";
        if (it->second.handle) SDL_CloseGamepad(it->second.handle);
        pads_.erase(it);
        Log::info("Input: {} disconnected", name);
        if (events_) events_->emit(GamepadChanged{name, false, (int)pads_.size()});
        break;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        if (e.gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) break;
        bool down = e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        pads_[e.gbutton.which].buttons[e.gbutton.button] = down;
        if (!down) break;
        lastDevice_ = Device::Gamepad;
        if (!capture) fire(Kind::PadButton, e.gbutton.button), anyPressed = true;
        else if (const char* n = nameOf(PAD_BUTTON, e.gbutton.button)) captured(n, Device::Gamepad);
        break;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (e.gaxis.axis >= SDL_GAMEPAD_AXIS_COUNT) break;
        float& axis = pads_[e.gaxis.which].axes[e.gaxis.axis];
        float old = axis;
        axis = std::clamp(e.gaxis.value / 32767.f, -1.f, 1.f);
        for (int sign : {1, -1}) {
            if (axisValue(old, sign) >= PRESS || axisValue(axis, sign) < PRESS) continue;
            lastDevice_ = Device::Gamepad;
            if (!capture) fire(Kind::PadAxis, e.gaxis.axis, sign);
            else if (const char* n = nameOf(PAD_AXIS, e.gaxis.axis, sign)) captured(n, Device::Gamepad);
        }
        break;
    }

    case SDL_EVENT_FINGER_DOWN:
        lastDevice_ = Device::Touch;
        touches_.push_back({(uint64_t)e.tfinger.fingerID, {}, {e.tfinger.x, e.tfinger.y}, true, false});
        if (!capture) fire(Kind::Touch, 0);
        break;
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
        for (Touch& t : touches_)
            if (t.id == (uint64_t)e.tfinger.fingerID && !t.ended) {
                t.norm = {e.tfinger.x, e.tfinger.y};
                t.ended = e.type != SDL_EVENT_FINGER_MOTION;
            }
        break;
    default: break;
    }
}

void Input::mapTouches(const std::function<Vec2(Vec2)>& normToView) {
    for (Touch& t : touches_) t.pos = normToView(t.norm);
}

// ---- state ----

float Input::axisValue(float raw, int sign) const {
    float v = raw * sign;
    if (v <= deadzone) return 0.f;
    return std::min(1.f, (v - deadzone) / (1.f - deadzone));
}

float Input::bindingValue(const Binding& b) const {
    if (b.kind != Kind::PadAxis) return bindingDown(b) ? 1.f : 0.f;
    float v = 0;
    for (auto& [id, pad] : pads_) v = std::max(v, axisValue(pad.axes[b.code], b.sign));
    return v;
}

bool Input::bindingDown(const Binding& b) const {
    switch (b.kind) {
    case Kind::Key: return !kbCaptured_ && SDL_GetKeyboardState(nullptr)[b.code];
    case Kind::Mouse: return !mouseCaptured_ && (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(b.code));
    case Kind::Wheel: return false;
    case Kind::Touch: return std::any_of(touches_.begin(), touches_.end(), [](const Touch& t) { return !t.ended; });
    case Kind::PadButton:
        for (auto& [id, pad] : pads_)
            if (pad.buttons[b.code]) return true;
        return false;
    case Kind::PadAxis: return bindingValue(b) >= PRESS;
    }
    return false;
}

bool Input::ctrlDown() const { return !kbCaptured_ && (SDL_GetModState() & SDL_KMOD_CTRL); }

bool Input::down(std::string_view action) const {
    auto it = bindings_.find(action);
    if (it == bindings_.end() || capturing() || !active(action)) return false;
    for (const Binding& b : it->second)
        if (bindingDown(b)) return true;
    return false;
}

float Input::value(std::string_view action) const {
    auto it = bindings_.find(action);
    if (it == bindings_.end() || capturing() || !active(action)) return 0.f;
    float v = 0;
    for (const Binding& b : it->second) v = std::max(v, bindingValue(b));
    return v;
}

bool Input::pressed(std::string_view action) const { return pressed_.count(action) > 0 && active(action); }

bool Input::matches(std::string_view action, const SDL_Event& e) const {
    auto it = bindings_.find(action);
    if (it == bindings_.end()) return false;
    for (const Binding& b : it->second) {
        if (e.type == SDL_EVENT_KEY_DOWN && b.kind == Kind::Key && b.code == e.key.scancode) return true;
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && b.kind == Kind::Mouse && b.code == e.button.button) return true;
        if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && b.kind == Kind::PadButton && b.code == e.gbutton.button) return true;
    }
    return false;
}

std::string Input::describe(std::string_view action) const {
    // A phone has no keyboard to show; its taps are mouse clicks, so the mouse names fit best.
    Device d = lastDevice_ == Device::Touch ? Device::KeyboardMouse : lastDevice_;
    std::string s = describe(action, d);
    return s == "?" ? describe(action, d == Device::Gamepad ? Device::KeyboardMouse : Device::Gamepad) : s;
}

std::string Input::describe(std::string_view action, Device device) const {
    std::string out;
    for (const std::string& n : keys(action, device)) out += (out.empty() ? "" : " / ") + (n == "`" ? std::string("~") : n);
    return out.empty() ? "?" : out;
}

// ---- changing keys ----

const Input::Action* Input::action(std::string_view name) const {
    for (const Action& a : actions_)
        if (a.name == name) return &a;
    return nullptr;
}

std::vector<std::string> Input::keys(std::string_view name, Device device) const {
    std::vector<std::string> out;
    if (const Action* a = action(name))
        for (const std::string& k : a->keys)
            if (deviceOf(k) == device) out.push_back(k);
    return out;
}

void Input::capture(std::string_view name, Device device, int index) {
    if (!action(name)) return;
    capturing_ = name;
    captureDevice_ = device;
    captureIndex_ = index;
}

void Input::captured(const std::string& key, Device device) {
    if (device != captureDevice_ || key.empty()) return;  // e.g. a gamepad button while waiting for a key
    std::string name = std::move(capturing_);
    capturing_.clear();
    const Action* a = action(name);
    if (!a) return;
    // Key `index` of this device is replaced; the key leaves any other place it had.
    std::vector<std::string> keys;
    int seen = 0;
    bool placed = false;
    for (const std::string& k : a->keys) {
        bool ofDevice = deviceOf(k) == device;
        if (ofDevice && seen++ == captureIndex_) keys.push_back(key), placed = true;
        else if (k != key) keys.push_back(k);
    }
    if (!placed) keys.push_back(key);
    for (const std::string& other : clashes(name, key)) {
        const Action* o = action(other);
        std::vector<std::string> rest = o->keys;
        std::erase(rest, key);
        setKeys(other, rest);
        Log::info("Input: {} taken from {}", key, other);
    }
    setKeys(name, keys);
    Log::info("Input: {} = {}", name, joinKeys(action(name)->keys));
}

bool Input::setKeys(std::string_view name, std::vector<std::string> keys) {
    auto it = std::find_if(actions_.begin(), actions_.end(), [&](const Action& a) { return a.name == name; });
    if (it == actions_.end()) return false;
    std::vector<std::string> unique;
    for (std::string& k : keys) {
        if (!validKey(k)) return false;
        if (std::find(unique.begin(), unique.end(), k) == unique.end()) unique.push_back(std::move(k));
    }
    it->keys = std::move(unique);
    if (it->changed()) overrides_[it->name] = it->keys;
    else overrides_.erase(it->name);
    rebuild(it->name);
    if (events_) events_->emit(BindingsChanged{it->name});
    return true;
}

void Input::removeKey(std::string_view name, Device device, int index) {
    const Action* a = action(name);
    if (!a) return;
    std::vector<std::string> keys;
    int seen = 0;
    for (const std::string& k : a->keys)
        if (deviceOf(k) != device || seen++ != index) keys.push_back(k);
    setKeys(name, keys);
}

void Input::resetKeys(std::string_view name) {
    if (const Action* a = action(name)) setKeys(name, a->defaults);
}

void Input::resetAll() {
    for (const Action& a : std::vector<Action>(actions_)) resetKeys(a.name);
}

std::vector<std::string> Input::clashes(std::string_view name, std::string_view key) const {
    std::vector<std::string> out;
    const Action* self = action(name);
    if (!self) return out;
    for (const Action& a : actions_)
        if (a.name != name && related(self->context, a.context) &&
            std::find(a.keys.begin(), a.keys.end(), key) != a.keys.end())
            out.push_back(a.name);
    return out;
}

}  // namespace px
