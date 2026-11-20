#pragma once
#include <string>

#include "script/lua_vm.h"

class Game;

// Lua side of the simulation: the `game` and `world` tables, events (`on`), console
// commands (`command`) and the persistent `store` table saved with the world.
struct ScriptApi {
    static void install(Game& game);
    static std::string serializeStore(Game& game);
    static void deserializeStore(Game& game, const std::string& data);

    static void push(lua_State* L, int v) { lua_pushinteger(L, v); }
    static void push(lua_State* L, float v) { lua_pushnumber(L, v); }
    static void push(lua_State* L, const std::string& v) { lua_pushlstring(L, v.data(), v.size()); }
    static void push(lua_State* L, const char* v) { lua_pushstring(L, v); }
};
