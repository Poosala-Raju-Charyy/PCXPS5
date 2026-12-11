#include "pcxps5/command_line.h"
#include "pcxps5/elf64_loader.h"

#include <iomanip>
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
    case pcxps5::Command::Inspect: {
        const auto loaded =
            pcxps5::load_elf64_file(parsed.arguments->title_path);
        if (!loaded.image) {
            std::cerr << "ELF inspection failed: " << loaded.error << '\n';
            return 4;
        }

        const auto& image = *loaded.image;
        std::cout << "ELF64 x86-64 "
                  << (image.position_independent ? "ET_DYN" : "ET_EXEC")
                  << "\nEntry point: 0x" << std::hex << image.entry_point
                  << std::dec << "\nLoadable segments: " << image.segments.size()
                  << '\n';
        for (const auto& segment : image.segments) {
            std::cout << "  0x" << std::hex << segment.virtual_address
                      << std::dec << " file=" << segment.file_size
                      << " memory=" << segment.memory_size
                      << " flags=" << ((segment.flags & 4U) != 0 ? 'R' : '-')
                      << ((segment.flags & 2U) != 0 ? 'W' : '-')
                      << ((segment.flags & 1U) != 0 ? 'X' : '-') << '\n';
        }
        return 0;
    }
    case pcxps5::Command::Launch:
        std::cerr << "Title loading is not implemented yet: "
                  << parsed.arguments->title_path.string() << '\n';
        return 3;
    }

    return 2;
}
