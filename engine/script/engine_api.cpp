#include "script/engine_api.h"

#include <sol/sol.hpp>

#include <algorithm>

#include "core/log.h"
#include "platform/engine.h"

namespace px {

namespace {
// The values joined the way print joins them: log.info("coins", 3) -> "coins  3".
std::string joined(const sol::variadic_args& args) {
    std::string line;
    for (const auto& v : args) {
        if (!line.empty()) line += "  ";
        size_t n = 0;
        const char* s = luaL_tolstring(v.lua_state(), v.stack_index(), &n);
        line.append(s, n);
        lua_pop(v.lua_state(), 1);
    }
    return line;
}

template <class C>
sol::table list(sol::state_view& lua, const C& items) {
    sol::table t = lua.create_table((int)items.size(), 0);
    int i = 0;
    for (const auto& item : items) t[++i] = item;
    return t;
}

float* volume(Audio& audio, const std::string& kind) {
    if (kind == "master") return &audio.masterVolume;
    if (kind == "sfx") return &audio.sfxVolume;
    if (kind == "music") return &audio.musicVolume;
    return nullptr;
}

void installLog(sol::state_view& lua) {
    sol::table log = lua.create_named_table("log");
    log.set_function("info", [](sol::variadic_args args) { Log::info("{}", joined(args)); });
    log.set_function("warn", [](sol::variadic_args args) { Log::warn("{}", joined(args)); });
    log.set_function("error", [](sol::variadic_args args) { Log::error("{}", joined(args)); });
}

void installInput(sol::state_view& lua, Input& input) {
    sol::table t = lua.create_named_table("input");
    t.set_function("down", [&input](const std::string& a) { return input.down(a); });
    t.set_function("pressed", [&input](const std::string& a) { return input.pressed(a); });
    t.set_function("value", [&input](const std::string& a) { return input.value(a); });
    t.set_function("describe", [&input](const std::string& a) { return input.describe(a); });
    t.set_function("context", [&input] { return input.context(); });
    t.set_function("set_context", [&input](const std::string& c) { input.setContext(c); });
    t.set_function("actions", [&input](sol::this_state s) {
        sol::state_view lua(s);
        std::vector<std::string> names;
        for (const Input::Action& a : input.actions()) names.push_back(a.name);
        return list(lua, names);
    });
    t.set_function("mouse", [&input] { return std::make_tuple(input.mouseView.x, input.mouseView.y, input.mouseInView); });
    t.set_function("touches", [&input](sol::this_state s) {
        sol::state_view lua(s);
        sol::table out = lua.create_table((int)input.touches().size(), 0);
        int i = 0;
        for (const Input::Touch& touch : input.touches())
            out[++i] = lua.create_table_with("id", touch.id, "x", touch.pos.x, "y", touch.pos.y, "began", touch.began,
                                             "ended", touch.ended);
        return out;
    });
}

void installAudio(sol::state_view& lua, Audio& audio) {
    sol::table t = lua.create_named_table("audio");
    t.set_function("play", [&audio](const std::string& id, sol::optional<float> vol, sol::optional<float> pan) {
        audio.play(id, vol.value_or(1.f), std::clamp(pan.value_or(0.f), -1.f, 1.f));
    });
    t.set_function("music", [&audio](const std::string& id, sol::optional<float> vol) { audio.playMusic(id, vol.value_or(0.6f)); });
    t.set_function("stop_music", [&audio] { audio.stopMusic(); });
    t.set_function("sounds", [&audio](sol::this_state s) {
        sol::state_view lua(s);
        return list(lua, audio.soundIds());
    });
    t.set_function("volume", [&audio](const std::string& kind) -> sol::optional<float> {
        if (float* v = volume(audio, kind)) return *v;
        return sol::nullopt;
    });
    t.set_function("set_volume", [&audio](const std::string& kind, float v) {
        float* to = volume(audio, kind);
        if (!to) throw sol::error("unknown volume '" + kind + "' (master, sfx, music)");
        *to = std::clamp(v, 0.f, 1.f);
    });
}

void installAssets(sol::state_view& lua, Assets& assets) {
    sol::table t = lua.create_named_table("assets");
    t.set_function("sprites", [&assets](sol::this_state s) {
        sol::state_view lua(s);
        std::vector<std::string> ids;
        assets.sprites().forEach([&](const std::string& id, const Sprite&) { ids.push_back(id); });
        return list(lua, ids);
    });
    t.set_function("has", [&assets](const std::string& id) { return assets.find(id) != nullptr; });
    t.set_function("sprite", [&assets](const std::string& id, sol::this_state s) -> sol::object {
        const Sprite* sp = assets.find(id);
        if (!sp) return sol::lua_nil;
        sol::state_view lua(s);
        return lua.create_table_with("w", sp->w, "h", sp->h, "frames", sp->frames, "fps", sp->fps, "foot_x", sp->footX,
                                     "foot_y", sp->footY);
    });
}

void installSettings(sol::state_view& lua, Engine& engine) {
    sol::table t = lua.create_named_table("settings");
    Settings& settings = engine.settings;
    t.set_function("get", [&settings](const std::string& key, sol::object def, sol::this_state s) -> sol::object {
        auto v = settings.get(key);
        if (!v) return def;
        return std::visit([&](const auto& x) { return sol::make_object(s, x); }, *v);
    });
    t.set_function("set", [&settings](const std::string& key, sol::object value) {
        if (value.is<bool>()) settings.set(key, value.as<bool>());
        else if (value.get_type() == sol::type::number) settings.set(key, value.as<double>());
        else if (value.is<std::string>()) settings.set(key, value.as<std::string>());
        else throw sol::error("settings.set: the value of '" + key + "' must be a boolean, number or string");
    });
    t.set_function("erase", [&settings](const std::string& key) { settings.erase(key); });
    t.set_function("keys", [&settings](sol::optional<std::string> prefix, sol::this_state s) {
        sol::state_view lua(s);
        return list(lua, settings.keys(prefix.value_or("")));
    });
    t.set_function("save", [&engine] { engine.saveSettings(); });
}

void installGfx(sol::state_view& lua, Engine& engine) {
    sol::table t = lua.create_named_table("gfx");
    Graphics& gfx = engine.gfx;
    t.set_function("fonts", [&gfx](sol::this_state s) {
        sol::state_view lua(s);
        std::vector<std::string> names;
        for (const FontDesc& d : gfx.fontDescs()) names.push_back(d.name);
        return list(lua, names);
    });
    t.set_function("text_width", [&gfx](const std::string& text, sol::optional<std::string> font, sol::optional<int> scale) {
        FontHandle h = font ? gfx.fonts().find(*font) : FontHandle{};
        return gfx.textWidth(text, std::max(1, scale.value_or(1)), h);
    });
    Renderer& r = engine.renderer;
    t.set_function("effects", [&r](sol::this_state s) {
        sol::state_view lua(s);
        sol::table out = lua.create_table((int)r.postEffects().size(), 0);
        int i = 0;
        for (const auto& e : r.postEffects())
            out[++i] = lua.create_table_with("name", e->name(), "enabled", e->enabled, "ready", e->ready());
        return out;
    });
    t.set_function("set_effect", [&r](const std::string& name, bool on) {
        PostEffect* e = r.postEffect(name);
        if (!e) throw sol::error("unknown post effect '" + name + "'");
        e->enabled = on;
    });
}

void installEngine(sol::state_view& lua, Engine& engine) {
    sol::table t = lua.create_named_table("engine");
    t.set_function("time", [&engine] { return engine.time(); });
    t.set_function("view", [&engine] { return std::make_tuple(engine.viewW(), engine.viewH(), engine.renderer.zoom()); });
    t.set_function("reload", [&engine] { engine.reload(); });
    t.set_function("quit", [&engine] { engine.quit(); });
}
}  // namespace

void installEngineApi(LuaVM& vm, Engine& engine) {
    sol::state_view lua(vm.L());
    installLog(lua);
    installInput(lua, engine.input);
    installAudio(lua, engine.audio);
    installAssets(lua, engine.assets);
    installSettings(lua, engine);
    installGfx(lua, engine);
    installEngine(lua, engine);
}

}  // namespace px
