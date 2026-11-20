#include "script/lua_vm.h"

#include "core/files.h"
#include "core/log.h"

namespace px {

namespace {
int luaPrint(lua_State* L) {
    std::string line;
    int n = lua_gettop(L);
    for (int i = 1; i <= n; ++i) {
        if (i > 1) line += "  ";
        line += luaL_tolstring(L, i, nullptr);
        lua_pop(L, 1);
    }
    Log::info("{}", line);
    return 0;
}

int traceback(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    luaL_traceback(L, L, msg ? msg : "(error object is not a string)", 1);
    return 1;
}
}  // namespace

LuaVM::LuaVM() { reset(); }

LuaVM::~LuaVM() {
    if (L_) lua_close(L_);
}

void LuaVM::reset() {
    if (L_) lua_close(L_);
    L_ = luaL_newstate();
    luaL_openlibs(L_);
    lua_register(L_, "print", luaPrint);
}

bool LuaVM::call(int nargs, int nresults) {
    int base = lua_gettop(L_) - nargs;
    lua_pushcfunction(L_, traceback);
    lua_insert(L_, base);
    int status = lua_pcall(L_, nargs, nresults, base);
    lua_remove(L_, base);
    if (status != LUA_OK) {
        lastError_ = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "unknown Lua error";
        lua_pop(L_, 1);
        Log::error("Lua: {}", lastError_);
        return false;
    }
    return true;
}

bool LuaVM::runString(const std::string& code, const std::string& chunkName) {
    if (luaL_loadbuffer(L_, code.data(), code.size(), chunkName.c_str()) != LUA_OK) {
        lastError_ = lua_tostring(L_, -1);
        lua_pop(L_, 1);
        Log::error("Lua: {}", lastError_);
        return false;
    }
    return call(0, 0);
}

bool LuaVM::runConsole(const std::string& line) {
    std::string expr = "return " + line;
    int base = lua_gettop(L_);
    if (luaL_loadbuffer(L_, expr.data(), expr.size(), "=console") != LUA_OK) {
        lua_pop(L_, 1);
        return runString(line);
    }
    if (!call(0, LUA_MULTRET)) return false;
    int n = lua_gettop(L_) - base;
    if (n > 0) {
        lua_getglobal(L_, "print");
        lua_insert(L_, base + 1);
        return call(n, 0);
    }
    return true;
}

bool LuaVM::runFile(const std::string& rel) {
    auto code = Files::read(rel);
    if (!code) {
        lastError_ = "cannot read " + rel;
        Log::error("Lua: {}", lastError_);
        return false;
    }
    return runString(*code, "@" + rel);
}

namespace lua {
std::string str(lua_State* L, int table, const char* key, const std::string& def) {
    lua_getfield(L, table, key);
    std::string out = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : def;
    lua_pop(L, 1);
    return out;
}

double num(lua_State* L, int table, const char* key, double def) {
    lua_getfield(L, table, key);
    double out = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : def;
    lua_pop(L, 1);
    return out;
}

bool boolean(lua_State* L, int table, const char* key, bool def) {
    lua_getfield(L, table, key);
    bool out = lua_isboolean(L, -1) ? lua_toboolean(L, -1) : def;
    lua_pop(L, 1);
    return out;
}

std::vector<std::string> strings(lua_State* L, int table, const char* key) {
    std::vector<std::string> out;
    lua_getfield(L, table, key);
    if (lua_type(L, -1) == LUA_TSTRING) {
        out.push_back(lua_tostring(L, -1));
    } else if (lua_istable(L, -1)) {
        int n = (int)lua_rawlen(L, -1);
        for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L, -1, i);
            if (lua_type(L, -1) == LUA_TSTRING) out.push_back(lua_tostring(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return out;
}

std::vector<double> numbers(lua_State* L, int table, const char* key) {
    std::vector<double> out;
    lua_getfield(L, table, key);
    if (lua_istable(L, -1)) {
        int n = (int)lua_rawlen(L, -1);
        for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L, -1, i);
            out.push_back(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return out;
}
}  // namespace lua

}  // namespace px
