#pragma once
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <string>

namespace px {

enum class LogLevel { Info, Warn, Error };

struct LogLine {
    LogLevel level;
    std::string text;
};

// Global log: keeps the last lines for the in-game console and forwards each line to a sink
// (stdout by default, SDL_Log in the client).
class Log {
public:
    template <class... A>
    static void info(std::format_string<A...> f, A&&... a) { write(LogLevel::Info, std::format(f, std::forward<A>(a)...)); }
    template <class... A>
    static void warn(std::format_string<A...> f, A&&... a) { write(LogLevel::Warn, std::format(f, std::forward<A>(a)...)); }
    template <class... A>
    static void error(std::format_string<A...> f, A&&... a) { write(LogLevel::Error, std::format(f, std::forward<A>(a)...)); }

    static void write(LogLevel level, std::string text);
    static void setSink(std::function<void(LogLevel, const std::string&)> sink);
    // Copy of the stored lines; `version` changes whenever a line is added.
    static std::deque<LogLine> lines();
    static uint64_t version();
    static void clear();
};

}  // namespace px
