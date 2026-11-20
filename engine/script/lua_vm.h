#pragma once
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace px {

// Owns one Lua state. Errors never throw or crash: they go to the log and the call returns false.
class LuaVM {
public:
    LuaVM();
    ~LuaVM();
    LuaVM(const LuaVM&) = delete;
    LuaVM& operator=(const LuaVM&) = delete;

    lua_State* L() const { return L_; }
    void reset();  // fresh state with the standard libraries and print -> log

    bool runFile(const std::string& rel);  // relative to the data root
    bool runString(const std::string& code, const std::string& chunkName = "=console");
    // A console line: an expression has its values printed (like the Lua REPL), anything else just runs.
    bool runConsole(const std::string& line);
    // Calls the function below `nargs` arguments on the stack, with a traceback on error.
    bool call(int nargs, int nresults);
    const std::string& lastError() const { return lastError_; }

private:
    lua_State* L_ = nullptr;
    std::string lastError_;
};

// Helpers for reading definition tables such as item{ id = "wood", stack = 99 }.
namespace lua {
std::string str(lua_State* L, int table, const char* key, const std::string& def = "");
double num(lua_State* L, int table, const char* key, double def = 0);
bool boolean(lua_State* L, int table, const char* key, bool def = false);
std::vector<std::string> strings(lua_State* L, int table, const char* key);
std::vector<double> numbers(lua_State* L, int table, const char* key);
// Calls fn for every array element of global/field table at `table`[key] that is a table.
template <class F>
void eachTable(lua_State* L, int table, const char* key, F fn) {
    lua_getfield(L, table, key);
    if (lua_istable(L, -1)) {
        int n = (int)lua_rawlen(L, -1);
        for (int i = 1; i <= n; ++i) {
            lua_rawgeti(L, -1, i);
            if (lua_istable(L, -1)) fn(lua_gettop(L));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
}
}  // namespace lua

}  // namespace px
