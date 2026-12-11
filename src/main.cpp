#include "pcxps5/command_line.h"

#include <iostream>

int main(int argc, const char* const argv[]) {
    const auto parsed = pcxps5::parse_arguments(argc, argv);
    if (!parsed.arguments) {
        std::cerr << "Error: " << parsed.error << "\n\n"
                  << pcxps5::usage_text();
        return 2;
    }

    switch (parsed.arguments->command) {
    case pcxps5::Command::Help:
        std::cout << pcxps5::usage_text();
        return 0;
    case pcxps5::Command::Version:
        std::cout << "PCXPS5 " << PCXPS5_VERSION << '\n';
        return 0;
    case pcxps5::Command::Launch:
        std::cerr << "Title loading is not implemented yet: "
                  << parsed.arguments->title_path.string() << '\n';
        return 3;
    }

    return 2;
}
