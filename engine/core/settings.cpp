#include "core/settings.h"

#include <format>
#include <sstream>

#include "core/files.h"
#include "core/log.h"
#include "script/lua_vm.h"

namespace px {

namespace {
// A Lua string literal: "]]" (two ] keys) would end a [[long string]] early.
std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (c == '\n') out += "\\n";
        else if ((unsigned char)c < 32) out += std::format("\\{:03}", (int)(unsigned char)c);
        else out += c;
    }
    return out + '"';
}
}  // namespace

bool Settings::load(const std::string& fullPath) {
    auto file = Files::readAbsolute(fullPath);
    if (!file) return false;
    const std::string& text = *file;
    LuaVM vm;
    lua_State* L = vm.L();
    // The file is plain data: run it with no libraries visible.
    if (luaL_loadbufferx(L, text.data(), text.size(), "=settings", "t") != LUA_OK) {
        Log::warn("Settings file is broken, using defaults: {}", lua_tostring(L, -1));
        return false;
    }
    lua_newtable(L);
    lua_setupvalue(L, -2, 1);  // empty _ENV
    if (!vm.call(0, 1) || !lua_istable(L, -1)) return false;
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_type(L, -2) == LUA_TSTRING) {
            std::string key = lua_tostring(L, -2);
            if (lua_isboolean(L, -1)) values_[key] = (bool)lua_toboolean(L, -1);
            else if (lua_type(L, -1) == LUA_TNUMBER) values_[key] = lua_tonumber(L, -1);
            else if (lua_type(L, -1) == LUA_TSTRING) values_[key] = std::string(lua_tostring(L, -1));
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return true;
}

bool Settings::save(const std::string& fullPath, const std::string& title) const {
    std::ostringstream out;
    out << "-- " << title << " settings. Safe to edit while the game is closed.\nreturn {\n";
    for (auto& [key, v] : values_) {
        out << "  [\"" << key << "\"] = ";
        if (auto b = std::get_if<bool>(&v)) out << (*b ? "true" : "false");
        else if (auto d = std::get_if<double>(&v)) out << *d;
        else out << quoted(std::get<std::string>(v));
        out << ",\n";
    }
    out << "}\n";
    return Files::writeAbsolute(fullPath, out.str());
}

std::optional<Settings::Value> Settings::get(const std::string& key) const {
    auto it = values_.find(key);
    if (it == values_.end()) return std::nullopt;
    return it->second;
}

std::vector<std::string> Settings::keys(const std::string& prefix) const {
    std::vector<std::string> out;
    for (auto it = values_.lower_bound(prefix); it != values_.end() && it->first.starts_with(prefix); ++it) out.push_back(it->first);
    return out;
}

bool Settings::getBool(const std::string& key, bool def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    auto b = std::get_if<bool>(&it->second);
    return b ? *b : def;
}

double Settings::getNumber(const std::string& key, double def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    auto d = std::get_if<double>(&it->second);
    return d ? *d : def;
}

std::string Settings::getString(const std::string& key, const std::string& def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    auto s = std::get_if<std::string>(&it->second);
    return s ? *s : def;
}

}  // namespace px
