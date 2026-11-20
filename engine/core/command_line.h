#pragma once
#include <string>
#include <vector>

namespace px {

// Program arguments without the exe name: flags (`--bench`) and flags with a value (`--bench 10`).
class CommandLine {
public:
    CommandLine() = default;
    CommandLine(int argc, char** argv);
    explicit CommandLine(std::vector<std::string> args) : args_(std::move(args)) {}

    bool has(const std::string& flag) const;
    // The word after `flag`, or `def` when the flag is missing or last.
    std::string value(const std::string& flag, const std::string& def = "") const;
    const std::vector<std::string>& all() const { return args_; }

private:
    std::vector<std::string> args_;
};

}  // namespace px
