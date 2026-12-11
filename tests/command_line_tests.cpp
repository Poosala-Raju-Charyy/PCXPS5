#include "pcxps5/command_line.h"

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

int main() {
    {
        const char* argv[] = {"pcxps5"};
        const auto result = pcxps5::parse_arguments(1, argv);
        require(result.arguments.has_value(), "no arguments show help");
        require(result.arguments->command == pcxps5::Command::Help,
                "default command is help");
    }

    {
        const char* argv[] = {"pcxps5", "--version"};
        const auto result = pcxps5::parse_arguments(2, argv);
        require(result.arguments.has_value(), "version parses");
        require(result.arguments->command == pcxps5::Command::Version,
                "version command is selected");
    }

    {
        const char* argv[] = {"pcxps5", "--inspect", "homebrew.elf"};
        const auto result = pcxps5::parse_arguments(3, argv);
        require(result.arguments.has_value(), "inspect parses");
        require(result.arguments->command == pcxps5::Command::Inspect,
                "inspect command is selected");
        require(result.arguments->title_path == "homebrew.elf",
                "inspect path is preserved");
    }

    {
        const char* argv[] = {"pcxps5", "--launch", "game.pkg"};
        const auto result = pcxps5::parse_arguments(3, argv);
        require(result.arguments.has_value(), "launch parses");
        require(result.arguments->command == pcxps5::Command::Launch,
                "launch command is selected");
        require(result.arguments->title_path == "game.pkg",
                "launch path is preserved");
    }

    {
        const char* argv[] = {"pcxps5", "--launch"};
        const auto result = pcxps5::parse_arguments(2, argv);
        require(!result.arguments.has_value(), "missing launch path is rejected");
        require(!result.error.empty(), "parse error is reported");
    }

    {
        const char* argv[] = {"pcxps5", "--help", "extra"};
        const auto result = pcxps5::parse_arguments(3, argv);
        require(!result.arguments.has_value(), "extra arguments are rejected");
    }

    return EXIT_SUCCESS;
}
