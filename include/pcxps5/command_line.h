#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace pcxps5 {

enum class Command {
    Help,
    Version,
    Inspect,
    Launch
};

struct Arguments {
    Command command{Command::Help};
    std::filesystem::path title_path;
};

struct ParseResult {
    std::optional<Arguments> arguments;
    std::string error;
};

[[nodiscard]] ParseResult parse_arguments(int argc, const char* const argv[]);
[[nodiscard]] const char* usage_text() noexcept;

} // namespace pcxps5
