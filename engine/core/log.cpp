#include "core/log.h"

#include <cstdio>
#include <mutex>

#include "core/profiler.h"

namespace px {

namespace {
constexpr size_t MAX_LINES = 1000;

std::mutex mutex;
std::deque<LogLine> stored;
uint64_t counter = 0;
std::function<void(LogLevel, const std::string&)> sink = [](LogLevel level, const std::string& text) {
    static const char* prefix[] = {"", "[warn] ", "[error] "};
    std::fprintf(level == LogLevel::Info ? stdout : stderr, "%s%s\n", prefix[(int)level], text.c_str());
};
}  // namespace

void Log::write(LogLevel level, std::string text) {
    std::function<void(LogLevel, const std::string&)> out;
    {
        std::lock_guard lock(mutex);
        stored.push_back({level, text});
        if (stored.size() > MAX_LINES) stored.pop_front();
        ++counter;
        out = sink;
    }
    if (out) out(level, text);
    Profiler::message(text, level != LogLevel::Info);  // Tracy's message list, on the timeline
}

void Log::setSink(std::function<void(LogLevel, const std::string&)> s) {
    std::lock_guard lock(mutex);
    sink = std::move(s);
}

std::deque<LogLine> Log::lines() {
    std::lock_guard lock(mutex);
    return stored;
}

uint64_t Log::version() {
    std::lock_guard lock(mutex);
    return counter;
}

void Log::clear() {
    std::lock_guard lock(mutex);
    stored.clear();
    ++counter;
}

}  // namespace px
