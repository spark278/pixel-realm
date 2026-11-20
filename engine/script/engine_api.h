#pragma once
#include "script/lua_vm.h"

namespace px {

class Engine;

// The engine's own Lua tables, so every game on the engine has them in its scripts and console:
//   log.info(...), log.warn(...), log.error(...)      values joined like print does
//   input.down(a), input.pressed(a), input.value(a)    an action of the bindings file (value: 0..1)
//   input.describe(a), input.actions(), input.context(), input.set_context(name)
//   input.mouse() -> x, y, in_view                     view pixels
//   input.touches() -> { {id, x, y, began, ended}, ... }
//   audio.play(id[, volume, pan]), audio.music(id[, volume]), audio.stop_music(), audio.sounds()
//   audio.volume(kind), audio.set_volume(kind, v)      kind: "master", "sfx", "music"
//   assets.sprites(), assets.has(id), assets.sprite(id) -> {w, h, frames, fps, foot_x, foot_y} or nil
//   settings.get(key[, default]), settings.set(key, value), settings.erase(key),
//   settings.keys([prefix]), settings.save()           value: boolean, number or string
//   gfx.fonts(), gfx.text_width(text[, font, scale])   fonts by name (Graphics::addFont, AppConfig::fonts)
//   gfx.effects() -> { {name, enabled, ready}, ... }, gfx.set_effect(name, on)   the post chain
//   engine.time(), engine.view() -> w, h, zoom, engine.reload(), engine.quit()
// Bindings are made with sol2. A wrong argument is a Lua error with a message (LuaVM logs it),
// never a crash. Parts that are off (no audio, headless) just do nothing and give empty answers.
//
// Engine::lua has them from the start: it runs the console of a game without its own Lua state.
// A game with its own state (its rules, mods) adds them there too.
void installEngineApi(LuaVM& vm, Engine& engine);

}  // namespace px
