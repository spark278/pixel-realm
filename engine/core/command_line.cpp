#include "core/command_line.h"

#include <algorithm>

namespace px {

CommandLine::CommandLine(int argc, char** argv) {
    if (argc > 1) args_.assign(argv + 1, argv + argc);
}

bool CommandLine::has(const std::string& flag) const { return std::find(args_.begin(), args_.end(), flag) != args_.end(); }

std::string CommandLine::value(const std::string& flag, const std::string& def) const {
    auto it = std::find(args_.begin(), args_.end(), flag);
    return it != args_.end() && it + 1 != args_.end() ? *(it + 1) : def;
}

}  // namespace px
