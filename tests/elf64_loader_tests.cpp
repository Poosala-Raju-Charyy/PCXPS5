#include "pcxps5/elf64_loader.h"

#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void write_u16(std::vector<std::byte>& bytes,
               std::size_t offset,
               std::uint16_t value) {
    bytes[offset] = static_cast<std::byte>(value & 0xff);
    bytes[offset + 1] = static_cast<std::byte>((value >> 8) & 0xff);
}

void write_u32(std::vector<std::byte>& bytes,
               std::size_t offset,
               std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes[offset + index] =
            static_cast<std::byte>((value >> (index * 8)) & 0xff);
    }
}

void write_u64(std::vector<std::byte>& bytes,
               std::size_t offset,
               std::uint64_t value) {
    for (std::size_t index = 0; index < 8; ++index) {
        bytes[offset + index] =
            static_cast<std::byte>((value >> (index * 8)) & 0xff);
    }
}

std::vector<std::byte> make_elf64() {
    constexpr std::size_t header_size = 64;
    constexpr std::size_t program_header_size = 56;
    constexpr std::size_t segment_offset = header_size + program_header_size;
    std::vector<std::byte> bytes(segment_offset + 4);

    bytes[0] = std::byte{0x7f};
    bytes[1] = std::byte{'E'};
    bytes[2] = std::byte{'L'};
    bytes[3] = std::byte{'F'};
    bytes[4] = std::byte{2};
    bytes[5] = std::byte{1};
    bytes[6] = std::byte{1};

    write_u16(bytes, 16, 2);
    write_u16(bytes, 18, 62);
    write_u32(bytes, 20, 1);
    write_u64(bytes, 24, 0x400000);
    write_u64(bytes, 32, header_size);
    write_u16(bytes, 52, header_size);
    write_u16(bytes, 54, program_header_size);
    write_u16(bytes, 56, 1);

    write_u32(bytes, header_size, 1);
    write_u32(bytes, header_size + 4, 5);
    write_u64(bytes, header_size + 8, segment_offset);
    write_u64(bytes, header_size + 16, 0x400000);
    write_u64(bytes, header_size + 32, 4);
    write_u64(bytes, header_size + 40, 8);
    write_u64(bytes, header_size + 48, 1);

    bytes[segment_offset] = std::byte{0x90};
    bytes[segment_offset + 1] = std::byte{0x90};
    bytes[segment_offset + 2] = std::byte{0x90};
    bytes[segment_offset + 3] = std::byte{0xc3};
    return bytes;
}

std::vector<std::byte> make_pie_with_relative_relocation() {
    constexpr std::size_t header_size = 64;
    constexpr std::size_t program_header_size = 56;
    constexpr std::size_t dynamic_offset =
        header_size + 2 * program_header_size;
    constexpr std::size_t rela_offset = dynamic_offset + 4 * 16;
    constexpr std::size_t target_offset = rela_offset + 24;
    std::vector<std::byte> bytes(target_offset + 8);

    bytes[0] = std::byte{0x7f};
    bytes[1] = std::byte{'E'};
    bytes[2] = std::byte{'L'};
    bytes[3] = std::byte{'F'};
    bytes[4] = std::byte{2};
    bytes[5] = std::byte{1};
    bytes[6] = std::byte{1};

    write_u16(bytes, 16, 3);
    write_u16(bytes, 18, 62);
    write_u32(bytes, 20, 1);
    write_u64(bytes, 24, 0x400000);
    write_u64(bytes, 32, header_size);
    write_u16(bytes, 52, header_size);
    write_u16(bytes, 54, program_header_size);
    write_u16(bytes, 56, 2);

    write_u32(bytes, 64, 1);
    write_u32(bytes, 64 + 4, 7);
    write_u64(bytes, 64 + 8, 0);
    write_u64(bytes, 64 + 16, 0x400000);
    write_u64(bytes, 64 + 32, bytes.size());
    write_u64(bytes, 64 + 40, bytes.size());
    write_u64(bytes, 64 + 48, 1);

    constexpr std::size_t dynamic_header = header_size + program_header_size;
    write_u32(bytes, dynamic_header, 2);
    write_u32(bytes, dynamic_header + 4, 6);
    write_u64(bytes, dynamic_header + 8, dynamic_offset);
    write_u64(bytes, dynamic_header + 16, 0x400000 + dynamic_offset);
    write_u64(bytes, dynamic_header + 32, 4 * 16);
    write_u64(bytes, dynamic_header + 40, 4 * 16);
    write_u64(bytes, dynamic_header + 48, 8);

    write_u64(bytes, dynamic_offset, 7);
    write_u64(bytes, dynamic_offset + 8, 0x400000 + rela_offset);
    write_u64(bytes, dynamic_offset + 16, 8);
    write_u64(bytes, dynamic_offset + 24, 24);
    write_u64(bytes, dynamic_offset + 32, 9);
    write_u64(bytes, dynamic_offset + 40, 24);
    write_u64(bytes, dynamic_offset + 48, 0);
    write_u64(bytes, dynamic_offset + 56, 0);

    write_u64(bytes, rela_offset, 0x400000 + target_offset);
    write_u64(bytes, rela_offset + 8, 8);
    write_u64(bytes, rela_offset + 16, 0x1234);
    return bytes;
}

std::uint64_t read_u64(const std::vector<std::byte>& bytes,
                       std::size_t offset) {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(
                     std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return value;
}

} // namespace

int main() {
    const auto valid_bytes = make_elf64();
    const auto loaded = pcxps5::load_elf64_image(valid_bytes);
    require(loaded.image.has_value(), "valid ELF64 image loads");
    require(loaded.image->entry_point == 0x400000, "entry point is parsed");
    require(!loaded.image->position_independent, "ET_EXEC is identified");
    require(loaded.image->segments.size() == 1, "loadable segment is parsed");
    require(loaded.image->segments[0].file_size == 4,
            "segment file size is parsed");
    require(loaded.image->segments[0].file_offset == 120,
            "segment file offset is parsed");
    require(loaded.image->segments[0].memory_size == 8,
            "segment memory size is parsed");
    require(loaded.image->segments[0].memory_data.size() == 8,
            "segment is loaded into a host buffer");
    require(loaded.image->segments[0].memory_data[0] == std::byte{0x90} &&
                loaded.image->segments[0].memory_data[3] == std::byte{0xc3},
            "segment file bytes are copied into memory");
    require(loaded.image->segments[0].memory_data[4] == std::byte{0},
            "segment zero-fill memory is initialized");

    {
        const auto mapped = pcxps5::map_elf64_image(*loaded.image, 0);
        require(mapped.image.has_value(), "ET_EXEC maps at its linked base");
        require(mapped.image->entry_point == 0x400000,
                "ET_EXEC entry point is preserved");
    }

    {
        auto pie_bytes = valid_bytes;
        write_u16(pie_bytes, 16, 3);
        const auto pie = pcxps5::load_elf64_image(pie_bytes);
        require(pie.image.has_value(), "ET_DYN image parses");
        const auto mapped = pcxps5::map_elf64_image(*pie.image, 0x10000000);
        require(mapped.image.has_value(), "ET_DYN maps at a selected base");
        require(mapped.image->entry_point == 0x10400000,
                "ET_DYN entry point is rebased");
        require(mapped.image->segments[0].virtual_address == 0x10400000,
                "ET_DYN segment address is rebased");
    }

    {
        const auto pie_bytes = make_pie_with_relative_relocation();
        const auto pie = pcxps5::load_elf64_image(pie_bytes);
        require(pie.image.has_value(), "PIE with RELA table parses");
        require(pie.image->relocations.size() == 1,
                "RELA relocation is parsed");
        const auto mapped = pcxps5::map_elf64_image(*pie.image, 0x10000000);
        require(mapped.image.has_value(), "relative relocation is applied");
        require(read_u64(mapped.image->segments[0].memory_data, 264) ==
                    0x10001234,
                "R_X86_64_RELATIVE uses the selected base and addend");
    }

    {
        auto pie_bytes = make_pie_with_relative_relocation();
        write_u64(pie_bytes, 240 + 8, 1);
        const auto pie = pcxps5::load_elf64_image(pie_bytes);
        require(pie.image.has_value(), "symbol relocation metadata parses");
        const auto mapped = pcxps5::map_elf64_image(*pie.image, 0x10000000);
        require(!mapped.image.has_value(),
                "unsupported symbol relocations are rejected");
    }

    {
        const auto invalid = pcxps5::map_elf64_image(*loaded.image, 0x1000);
        require(!invalid.image.has_value(), "ET_EXEC cannot be rebased");
    }

    {
        const std::vector<std::byte> truncated(12);
        const auto result = pcxps5::load_elf64_image(truncated);
        require(!result.image.has_value(), "truncated ELF header is rejected");
        require(!result.error.empty(), "truncated image reports an error");
    }

    {
        auto invalid = valid_bytes;
        write_u16(invalid, 18, 3);
        const auto result = pcxps5::load_elf64_image(invalid);
        require(!result.image.has_value(), "non-x86-64 image is rejected");
    }

    {
        auto invalid = valid_bytes;
        write_u64(invalid, 64 + 32, 9);
        const auto result = pcxps5::load_elf64_image(invalid);
        require(!result.image.has_value(), "file size greater than memory is rejected");
    }

    {
        auto invalid = valid_bytes;
        write_u64(invalid, 64 + 8, 0xffffffffffffffffULL);
        const auto result = pcxps5::load_elf64_image(invalid);
        require(!result.image.has_value(), "out-of-range segment data is rejected");
    }

    {
        auto invalid = valid_bytes;
        write_u64(invalid, 24, 0x500000);
        const auto result = pcxps5::load_elf64_image(invalid);
        require(!result.image.has_value(), "entry outside executable segment is rejected");
    }

    return EXIT_SUCCESS;
}
