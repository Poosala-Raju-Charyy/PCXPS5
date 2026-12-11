#include "pcxps5/command_line.h"

#include <string_view>

namespace pcxps5 {

ParseResult parse_arguments(int argc, const char* const argv[]) {
    if (argc <= 1) {
        return {Arguments{}, {}};
    }

    const std::string_view command(argv[1]);
    if (command == "--help" || command == "-h") {
        if (argc != 2) {
            return {std::nullopt, "--help does not accept additional arguments"};
        }
        return {Arguments{Command::Help, {}}, {}};
    }

    if (command == "--version" || command == "-v") {
        if (argc != 2) {
            return {std::nullopt, "--version does not accept additional arguments"};
        }
        return {Arguments{Command::Version, {}}, {}};
    }

    if (command == "--inspect") {
        if (argc != 3 || argv[2] == nullptr || argv[2][0] == '\0') {
            return {std::nullopt, "--inspect requires exactly one ELF64 path"};
        }
        return {Arguments{Command::Inspect, argv[2]}, {}};
    }

    if (command == "--launch") {
        if (argc != 3 || argv[2] == nullptr || argv[2][0] == '\0') {
            return {std::nullopt, "--launch requires exactly one title path"};
        }
        return {Arguments{Command::Launch, argv[2]}, {}};
    }

    return {std::nullopt, "unknown command: " + std::string(command)};
}

const char* usage_text() noexcept {
    return "Usage:\n"
           "  pcxps5 --help\n"
           "  pcxps5 --version\n"
           "  pcxps5 --inspect <elf64-path>\n"
           "  pcxps5 --launch <title-path>\n";
}

} // namespace pcxps5
