#include "script_api.h"

#include <algorithm>

#include "core/log.h"
#include "game.h"

using namespace px;

namespace {
// Event dispatch, console commands and (de)serialization of the `store` table, in Lua itself.
constexpr const char* PRELUDE = R"lua(
local handlers = {}
commands = {}
store = {}

-- on("object_broken", function(id, x, y) ... end)
function on(event, fn) handlers[event] = handlers[event] or {}; table.insert(handlers[event], fn) end
-- command("give", "give <item> [count]", function(item, count) ... end)
function command(name, help, fn) commands[name] = { help = help, fn = fn } end

function __reset_handlers() handlers = {}; commands = {} end

function __emit(event, ...)
  local list = handlers[event]
  if not list then return end
  for _, fn in ipairs(list) do
    local ok, err = xpcall(fn, debug.traceback, ...)
    if not ok then print_error(err) end
  end
end

function __describe(v)
  if type(v) ~= "table" then return tostring(v) end
  local parts = {}
  for k, x in pairs(v) do parts[#parts + 1] = tostring(k) .. "=" .. tostring(x) end
  table.sort(parts)
  return "{ " .. table.concat(parts, ", ") .. " }"
end

function __run_command(line)
  local words = {}
  for w in line:gmatch("%S+") do words[#words + 1] = w end
  local cmd = commands[words[1] or ""]
  if cmd then
    table.remove(words, 1)
    for i, w in ipairs(words) do words[i] = tonumber(w) or w end
    cmd.fn(table.unpack(words))
    return
  end
  local fn, err = load("return " .. line, "=console")
  if not fn then fn, err = load(line, "=console") end
  if not fn then error(err, 0) end
  local results = table.pack(fn())
  if results.n > 0 then
    local parts = {}
    for i = 1, results.n do parts[i] = __describe(results[i]) end
    print(table.concat(parts, "  "))
  end
end

function __serialize(v)
  local t = type(v)
  if t == "number" or t == "boolean" then return tostring(v) end
  if t == "string" then return string.format("%q", v) end
  if t == "table" then
    local parts = {}
    for k, x in pairs(v) do
      local kt, xt = type(k), type(x)
      if (kt == "string" or kt == "number") and xt ~= "function" and xt ~= "userdata" and xt ~= "thread" then
        parts[#parts + 1] = "[" .. __serialize(k) .. "]=" .. __serialize(x)
      end
    end
    return "{" .. table.concat(parts, ",") .. "}"
  end
  return "nil"
end

function __deserialize(s)
  local fn = load("return " .. s, "=store", "t", {})
  local ok, value = pcall(fn or function() return {} end)
  return ok and type(value) == "table" and value or {}
end
)lua";

Game& self(lua_State* L) { return *static_cast<Game*>(lua_touserdata(L, lua_upvalueindex(1))); }

ItemId checkItem(lua_State* L, int arg) {
    const char* id = luaL_checkstring(L, arg);
    ItemId item = self(L).content().findItem(id);
    if (item == NONE) luaL_error(L, "unknown item '%s'", id);
    return item;
}

int printError(lua_State* L) {
    Log::error("Lua: {}", luaL_tolstring(L, 1, nullptr));
    return 0;
}

// ---- game.* ----
int gameMessage(lua_State* L) {
    self(L).message(luaL_checkstring(L, 1), luaL_optstring(L, 2, ""));
    return 0;
}

int gameSound(lua_State* L) {
    Game& g = self(L);
    Vec2 pos = g.player().pos;
    if (lua_gettop(L) >= 3) pos = {(float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3)};
    g.sound(luaL_checkstring(L, 1), pos);
    return 0;
}

int gameGive(lua_State* L) {
    ItemId item = checkItem(L, 1);
    int count = (int)luaL_optinteger(L, 2, 1);
    lua_pushinteger(L, count - self(L).addItem(item, count));
    return 1;
}

int gameTake(lua_State* L) {
    ItemId item = checkItem(L, 1);
    int count = (int)luaL_optinteger(L, 2, 1);
    Game& g = self(L);
    int taken = std::min(count, g.countItem(item));
    g.removeItem(item, taken);
    lua_pushinteger(L, taken);
    return 1;
}

int gameCount(lua_State* L) {
    lua_pushinteger(L, self(L).countItem(checkItem(L, 1)));
    return 1;
}

int gamePlayer(lua_State* L) {
    const Player& p = self(L).player();
    lua_createtable(L, 0, 7);
    lua_pushstring(L, p.appearance.name.c_str()), lua_setfield(L, -2, "name");
    lua_pushstring(L, p.appearance.body.c_str()), lua_setfield(L, -2, "body");
    lua_pushnumber(L, p.pos.x), lua_setfield(L, -2, "x");
    lua_pushnumber(L, p.pos.y), lua_setfield(L, -2, "y");
    lua_pushnumber(L, p.health), lua_setfield(L, -2, "health");
    lua_pushnumber(L, p.hunger), lua_setfield(L, -2, "hunger");
    lua_pushinteger(L, p.selected + 1), lua_setfield(L, -2, "slot");
    return 1;
}

int gameSetHealth(lua_State* L) {
    self(L).player().health = (float)std::clamp(luaL_checknumber(L, 1), 0.0, 100.0);
    return 0;
}

int gameSetHunger(lua_State* L) {
    self(L).player().hunger = (float)std::clamp(luaL_checknumber(L, 1), 0.0, 100.0);
    return 0;
}

int gameTeleport(lua_State* L) {
    self(L).player().teleport({(float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2)});
    return 0;
}

int gameTime(lua_State* L) {
    lua_pushnumber(L, self(L).timeOfDay());
    return 1;
}

int gameSetTime(lua_State* L) {
    self(L).setTimeOfDay((float)luaL_checknumber(L, 1));
    return 0;
}

int gameDay(lua_State* L) {
    lua_pushinteger(L, self(L).day());
    return 1;
}

int gameItems(lua_State* L) {
    const Content& c = self(L).content();
    lua_createtable(L, (int)c.items.size(), 0);
    for (size_t i = 1; i < c.items.size(); ++i) {
        lua_pushstring(L, c.items[i].id.c_str());
        lua_rawseti(L, -2, (lua_Integer)i);
    }
    return 1;
}

int gameItemName(lua_State* L) {
    lua_pushstring(L, self(L).content().item(checkItem(L, 1)).name.c_str());
    return 1;
}

// ---- world.* ----
int worldGround(lua_State* L) {
    Game& g = self(L);
    lua_pushstring(L, g.content().ground(g.world().ground((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2))).id.c_str());
    return 1;
}

int worldSetGround(lua_State* L) {
    Game& g = self(L);
    const char* id = luaL_checkstring(L, 3);
    GroundId ground = g.content().findGround(id);
    if (ground == NONE) return luaL_error(L, "unknown ground '%s'", id);
    g.world().setGround((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2), ground);
    return 0;
}

int worldObject(lua_State* L) {
    Game& g = self(L);
    ObjectId o = g.world().object((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2));
    if (o == NONE) lua_pushnil(L);
    else lua_pushstring(L, g.content().object(o).id.c_str());
    return 1;
}

int worldSetObject(lua_State* L) {
    Game& g = self(L);
    ObjectId o = NONE;
    if (!lua_isnoneornil(L, 3)) {
        const char* id = luaL_checkstring(L, 3);
        o = g.content().findObject(id);
        if (o == NONE) return luaL_error(L, "unknown object '%s'", id);
    }
    g.world().setObject((int)luaL_checkinteger(L, 1), (int)luaL_checkinteger(L, 2), o);
    return 0;
}

int worldSeed(lua_State* L) {
    lua_pushinteger(L, self(L).world().seed());
    return 1;
}

void registerTable(lua_State* L, Game& game, const char* name, std::initializer_list<luaL_Reg> fns) {
    lua_newtable(L);
    for (const luaL_Reg& r : fns) {
        lua_pushlightuserdata(L, &game);
        lua_pushcclosure(L, r.func, 1);
        lua_setfield(L, -2, r.name);
    }
    lua_setglobal(L, name);
}
}  // namespace

void ScriptApi::install(Game& game) {
    lua_State* L = game.lua_.L();
    lua_register(L, "print_error", printError);
    registerTable(L, game, "game",
                  {{"message", gameMessage}, {"sound", gameSound}, {"give", gameGive}, {"take", gameTake},
                   {"count", gameCount}, {"player", gamePlayer}, {"set_health", gameSetHealth},
                   {"set_hunger", gameSetHunger}, {"teleport", gameTeleport}, {"time", gameTime},
                   {"set_time", gameSetTime}, {"day", gameDay}, {"items", gameItems}, {"item_name", gameItemName}});
    registerTable(L, game, "world",
                  {{"ground", worldGround}, {"set_ground", worldSetGround}, {"object", worldObject},
                   {"set_object", worldSetObject}, {"seed", worldSeed}});
    game.lua_.runString(PRELUDE, "=script prelude");
}

std::string ScriptApi::serializeStore(Game& game) {
    lua_State* L = game.lua_.L();
    lua_getglobal(L, "__serialize");
    lua_getglobal(L, "store");
    if (!game.lua_.call(1, 1)) return "{}";
    std::string out = lua_tostring(L, -1) ? lua_tostring(L, -1) : "{}";
    lua_pop(L, 1);
    return out;
}

void ScriptApi::deserializeStore(Game& game, const std::string& data) {
    lua_State* L = game.lua_.L();
    lua_getglobal(L, "__deserialize");
    lua_pushlstring(L, data.data(), data.size());
    if (game.lua_.call(1, 1)) lua_setglobal(L, "store");
}
