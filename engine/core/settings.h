#pragma once
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace px {

// Player settings ("graphics.shaders", "audio.master"...) kept in the user folder as a
// readable Lua file, so they survive updates and can be edited by hand.
class Settings {
public:
    using Value = std::variant<bool, double, std::string>;

    // False when the file is missing or broken (nothing changes then: defaults stay). The file runs
    // with an empty environment, so it can hold data but reach no library.
    bool load(const std::string& fullPath);
    // `title` names the game in the header comment of the file.
    bool save(const std::string& fullPath, const std::string& title) const;

    bool getBool(const std::string& key, bool def) const;
    double getNumber(const std::string& key, double def) const;
    std::string getString(const std::string& key, const std::string& def) const;
    std::optional<Value> get(const std::string& key) const;  // of any type; none when not set
    void set(const std::string& key, Value v) { values_[key] = std::move(v); }
    void erase(const std::string& key) { values_.erase(key); }
    std::vector<std::string> keys(const std::string& prefix = "") const;  // sorted

private:
    std::map<std::string, Value> values_;
};

}  // namespace px
