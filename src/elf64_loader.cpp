#include "pcxps5/elf64_loader.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <limits>
#include <new>
#include <string_view>
#include <utility>

namespace pcxps5 {
namespace {

constexpr std::size_t kElfHeaderSize = 64;
constexpr std::size_t kProgramHeaderSize = 56;
constexpr std::uint32_t kLoadSegment = 1;
constexpr std::uint32_t kExecuteFlag = 1;
constexpr std::uint16_t kExecutable = 2;
constexpr std::uint16_t kPositionIndependent = 3;
constexpr std::uint16_t kX86_64 = 62;

bool range_fits(std::uint64_t offset, std::uint64_t size, std::size_t total) {
    return offset <= total && size <= total - static_cast<std::size_t>(offset);
}

bool read_u16(std::span<const std::byte> bytes,
              std::size_t offset,
              std::uint16_t& value) {
    if (!range_fits(offset, sizeof(value), bytes.size())) {
        return false;
    }
    value = static_cast<std::uint16_t>(
        std::to_integer<std::uint8_t>(bytes[offset]) |
        (static_cast<std::uint16_t>(
             std::to_integer<std::uint8_t>(bytes[offset + 1]))
         << 8));
    return true;
}

bool read_u32(std::span<const std::byte> bytes,
              std::size_t offset,
              std::uint32_t& value) {
    if (!range_fits(offset, sizeof(value), bytes.size())) {
        return false;
    }
    value = 0;
    for (std::size_t index = 0; index < sizeof(value); ++index) {
        value |= static_cast<std::uint32_t>(
                     std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return true;
}

bool read_u64(std::span<const std::byte> bytes,
              std::size_t offset,
              std::uint64_t& value) {
    if (!range_fits(offset, sizeof(value), bytes.size())) {
        return false;
    }
    value = 0;
    for (std::size_t index = 0; index < sizeof(value); ++index) {
        value |= static_cast<std::uint64_t>(
                     std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return true;
}

Elf64LoadResult failure(std::string_view message) {
    return {std::nullopt, std::string(message)};
}

} // namespace

Elf64LoadResult load_elf64_image(std::span<const std::byte> file_data) {
    if (file_data.size() < kElfHeaderSize) {
        return failure("file is shorter than an ELF64 header");
    }

    constexpr std::array<std::uint8_t, 4> elf_magic{0x7f, 'E', 'L', 'F'};
    for (std::size_t index = 0; index < elf_magic.size(); ++index) {
        if (std::to_integer<std::uint8_t>(file_data[index]) != elf_magic[index]) {
            return failure("file is not an ELF image");
        }
    }

    if (std::to_integer<std::uint8_t>(file_data[4]) != 2) {
        return failure("only ELF64 images are supported");
    }
    if (std::to_integer<std::uint8_t>(file_data[5]) != 1) {
        return failure("only little-endian ELF images are supported");
    }
    if (std::to_integer<std::uint8_t>(file_data[6]) != 1) {
        return failure("unsupported ELF identification version");
    }

    std::uint16_t type = 0;
    std::uint16_t machine = 0;
    std::uint32_t version = 0;
    std::uint64_t entry_point = 0;
    std::uint64_t program_header_offset = 0;
    std::uint16_t header_size = 0;
    std::uint16_t program_header_entry_size = 0;
    std::uint16_t program_header_count = 0;
    if (!read_u16(file_data, 16, type) ||
        !read_u16(file_data, 18, machine) ||
        !read_u32(file_data, 20, version) ||
        !read_u64(file_data, 24, entry_point) ||
        !read_u64(file_data, 32, program_header_offset) ||
        !read_u16(file_data, 52, header_size) ||
        !read_u16(file_data, 54, program_header_entry_size) ||
        !read_u16(file_data, 56, program_header_count)) {
        return failure("ELF header is truncated");
    }

    if (version != 1 || header_size < kElfHeaderSize ||
        header_size > file_data.size()) {
        return failure("invalid ELF header version or size");
    }
    if (machine != kX86_64) {
        return failure("only x86-64 ELF images are supported");
    }
    if (type != kExecutable && type != kPositionIndependent) {
        return failure("only ET_EXEC and ET_DYN ELF images are supported");
    }
    if (program_header_entry_size < kProgramHeaderSize ||
        program_header_count == 0 ||
        program_header_offset < header_size) {
        return failure("ELF image has no valid program-header table");
    }

    const auto table_size =
        static_cast<std::uint64_t>(program_header_entry_size) *
        program_header_count;
    if (program_header_offset >
            std::numeric_limits<std::uint64_t>::max() - table_size ||
        !range_fits(program_header_offset, table_size, file_data.size())) {
        return failure("program-header table extends beyond the file");
    }

    Elf64Image image;
    image.entry_point = entry_point;
    image.position_independent = type == kPositionIndependent;
    bool entry_point_is_executable = false;

    for (std::uint16_t index = 0; index < program_header_count; ++index) {
        const auto header_offset = static_cast<std::size_t>(
            program_header_offset +
            static_cast<std::uint64_t>(index) * program_header_entry_size);
        std::uint32_t segment_type = 0;
        if (!read_u32(file_data, header_offset, segment_type)) {
            return failure("program header is truncated");
        }
        if (segment_type != kLoadSegment) {
            continue;
        }

        std::uint32_t flags = 0;
        std::uint64_t offset = 0;
        std::uint64_t virtual_address = 0;
        std::uint64_t file_size = 0;
        std::uint64_t memory_size = 0;
        std::uint64_t alignment = 0;
        if (!read_u32(file_data, header_offset + 4, flags) ||
            !read_u64(file_data, header_offset + 8, offset) ||
            !read_u64(file_data, header_offset + 16, virtual_address) ||
            !read_u64(file_data, header_offset + 32, file_size) ||
            !read_u64(file_data, header_offset + 40, memory_size) ||
            !read_u64(file_data, header_offset + 48, alignment)) {
            return failure("loadable segment header is truncated");
        }

        if (file_size > memory_size ||
            !range_fits(offset, file_size, file_data.size()) ||
            virtual_address >
                std::numeric_limits<std::uint64_t>::max() - memory_size) {
            return failure("loadable segment has invalid bounds");
        }
        if (alignment > 1 &&
            ((alignment & (alignment - 1)) != 0 ||
             virtual_address % alignment != offset % alignment)) {
            return failure("loadable segment has invalid alignment");
        }

        if ((flags & kExecuteFlag) != 0 &&
            entry_point >= virtual_address &&
            entry_point - virtual_address < memory_size) {
            entry_point_is_executable = true;
        }

        Elf64Segment segment;
        segment.virtual_address = virtual_address;
        segment.file_size = file_size;
        segment.memory_size = memory_size;
        segment.alignment = alignment;
        segment.file_offset = offset;
        segment.flags = flags;
        if (memory_size > std::numeric_limits<std::size_t>::max() ||
            memory_size > std::vector<std::byte>().max_size()) {
            return failure("loadable segment exceeds host addressable memory");
        }
        try {
            segment.memory_data.resize(
                static_cast<std::size_t>(memory_size), std::byte{0});
            const auto segment_file_data = file_data.subspan(
                static_cast<std::size_t>(offset),
                static_cast<std::size_t>(file_size));
            std::copy(
                segment_file_data.begin(),
                segment_file_data.end(),
                segment.memory_data.begin());
            image.segments.push_back(std::move(segment));
        } catch (const std::bad_alloc&) {
            return failure("not enough memory to load ELF segment");
        }
    }

    if (image.segments.empty()) {
        return failure("ELF image contains no loadable segments");
    }
    if (!entry_point_is_executable) {
        return failure("entry point is not inside an executable loadable segment");
    }

    return {std::move(image), {}};
}

Elf64LoadResult load_elf64_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return failure("could not open input file");
    }

    const auto end = file.tellg();
    if (end < 0) {
        return failure("could not determine input file size");
    }
    const auto size = static_cast<std::uintmax_t>(end);
    if (size > std::vector<std::byte>().max_size() ||
        size > static_cast<std::uintmax_t>(
                   std::numeric_limits<std::streamsize>::max())) {
        return failure("input file is too large for this host");
    }

    std::vector<std::byte> bytes;
    try {
        bytes.resize(static_cast<std::size_t>(size));
    } catch (const std::bad_alloc&) {
        return failure("not enough memory to read input file");
    }
    file.seekg(0, std::ios::beg);
    if (!bytes.empty() &&
        !file.read(reinterpret_cast<char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()))) {
        return failure("could not read complete input file");
    }
    return load_elf64_image(bytes);
}

} // namespace pcxps5
