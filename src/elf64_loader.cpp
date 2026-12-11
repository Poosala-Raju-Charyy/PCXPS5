#include "pcxps5/elf64_loader.h"

#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <limits>
#include <new>
#include <optional>
#include <string_view>
#include <utility>

namespace pcxps5 {
namespace {

constexpr std::size_t kElfHeaderSize = 64;
constexpr std::size_t kProgramHeaderSize = 56;
constexpr std::uint32_t kLoadSegment = 1;
constexpr std::uint32_t kDynamicSegment = 2;
constexpr std::uint32_t kExecuteFlag = 1;
constexpr std::uint16_t kExecutable = 2;
constexpr std::uint16_t kPositionIndependent = 3;
constexpr std::uint16_t kX86_64 = 62;
constexpr std::uint32_t kX86_64RelativeRelocation = 8;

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

bool add_signed(std::uint64_t value,
                std::int64_t addend,
                std::uint64_t& result) {
    if (addend >= 0) {
        const auto positive_addend = static_cast<std::uint64_t>(addend);
        if (value > std::numeric_limits<std::uint64_t>::max() - positive_addend) {
            return false;
        }
        result = value + positive_addend;
        return true;
    }

    const auto magnitude =
        static_cast<std::uint64_t>(-(addend + 1)) + std::uint64_t{1};
    if (value < magnitude) {
        return false;
    }
    result = value - magnitude;
    return true;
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
    std::optional<std::pair<std::uint64_t, std::uint64_t>> dynamic_segment;

    for (std::uint16_t index = 0; index < program_header_count; ++index) {
        const auto header_offset = static_cast<std::size_t>(
            program_header_offset +
            static_cast<std::uint64_t>(index) * program_header_entry_size);
        std::uint32_t segment_type = 0;
        if (!read_u32(file_data, header_offset, segment_type)) {
            return failure("program header is truncated");
        }
        if (segment_type == kDynamicSegment) {
            if (dynamic_segment) {
                return failure("ELF image contains multiple dynamic segments");
            }
            std::uint64_t offset = 0;
            std::uint64_t file_size = 0;
            std::uint64_t memory_size = 0;
            if (!read_u64(file_data, header_offset + 8, offset) ||
                !read_u64(file_data, header_offset + 32, file_size) ||
                !read_u64(file_data, header_offset + 40, memory_size) ||
                file_size > memory_size ||
                !range_fits(offset, file_size, file_data.size()) ||
                file_size % 16 != 0) {
                return failure("dynamic segment has invalid bounds");
            }
            dynamic_segment = std::pair{offset, file_size};
            continue;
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

    if (dynamic_segment) {
        std::optional<std::uint64_t> rela_address;
        std::optional<std::uint64_t> rela_size;
        std::optional<std::uint64_t> rela_entry_size;
        std::optional<std::uint64_t> rel_size;
        bool terminated = false;
        const auto [dynamic_offset, dynamic_size] = *dynamic_segment;

        for (std::uint64_t offset = 0; offset < dynamic_size; offset += 16) {
            std::uint64_t tag_bits = 0;
            std::uint64_t value = 0;
            if (!read_u64(file_data,
                          static_cast<std::size_t>(dynamic_offset + offset),
                          tag_bits) ||
                !read_u64(file_data,
                          static_cast<std::size_t>(dynamic_offset + offset + 8),
                          value)) {
                return failure("dynamic table is truncated");
            }
            const auto tag = std::bit_cast<std::int64_t>(tag_bits);
            if (tag == 0) {
                terminated = true;
                break;
            }
            if (tag == 7) {
                rela_address = value;
            } else if (tag == 8) {
                rela_size = value;
            } else if (tag == 9) {
                rela_entry_size = value;
            } else if (tag == 18) {
                rel_size = value;
            }
        }
        if (!terminated) {
            return failure("dynamic table has no DT_NULL terminator");
        }
        if (rel_size.value_or(0) != 0) {
            return failure("DT_REL relocations are not supported; expected DT_RELA");
        }

        const auto total_rela_size = rela_size.value_or(0);
        if (total_rela_size != 0) {
            constexpr std::uint64_t kRelaEntrySize = 24;
            if (!rela_address || rela_entry_size != kRelaEntrySize ||
                total_rela_size % kRelaEntrySize != 0) {
                return failure("invalid DT_RELA table metadata");
            }

            std::optional<std::uint64_t> rela_file_offset;
            for (const auto& segment : image.segments) {
                if (*rela_address < segment.virtual_address) {
                    continue;
                }
                const auto delta = *rela_address - segment.virtual_address;
                if (delta <= segment.file_size &&
                    total_rela_size <= segment.file_size - delta) {
                    rela_file_offset = segment.file_offset + delta;
                    break;
                }
            }
            if (!rela_file_offset ||
                !range_fits(*rela_file_offset, total_rela_size, file_data.size())) {
                return failure("DT_RELA table is outside file-backed load segments");
            }

            const auto relocation_count = total_rela_size / kRelaEntrySize;
            try {
                image.relocations.reserve(
                    static_cast<std::size_t>(relocation_count));
                for (std::uint64_t index = 0; index < relocation_count; ++index) {
                    const auto entry_offset = static_cast<std::size_t>(
                        *rela_file_offset + index * kRelaEntrySize);
                    std::uint64_t target_address = 0;
                    std::uint64_t info = 0;
                    std::uint64_t addend_bits = 0;
                    if (!read_u64(file_data, entry_offset, target_address) ||
                        !read_u64(file_data, entry_offset + 8, info) ||
                        !read_u64(file_data, entry_offset + 16, addend_bits)) {
                        return failure("DT_RELA entry is truncated");
                    }
                    image.relocations.push_back(
                        {target_address,
                         static_cast<std::uint32_t>(info & 0xffffffffU),
                         static_cast<std::uint32_t>(info >> 32),
                         std::bit_cast<std::int64_t>(addend_bits)});
                }
            } catch (const std::bad_alloc&) {
                return failure("not enough memory to read DT_RELA entries");
            }
        }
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

Elf64MapResult map_elf64_image(
    const Elf64Image& image,
    std::uint64_t load_base) {
    if (!image.position_independent && load_base != 0) {
        return {std::nullopt, "ET_EXEC images cannot be rebased"};
    }

    if (load_base >
        std::numeric_limits<std::uint64_t>::max() - image.entry_point) {
        return {std::nullopt, "rebased entry point overflows"};
    }

    MappedElf64Image mapped;
    mapped.entry_point = image.entry_point + load_base;
    mapped.load_base = load_base;
    try {
        mapped.segments = image.segments;
    } catch (const std::bad_alloc&) {
        return {std::nullopt, "not enough memory to map ELF segments"};
    }

    for (auto& segment : mapped.segments) {
        if (segment.alignment > 1 && load_base % segment.alignment != 0) {
            return {std::nullopt, "load base violates segment alignment"};
        }
        if (segment.virtual_address >
                std::numeric_limits<std::uint64_t>::max() - segment.memory_size ||
            load_base >
                std::numeric_limits<std::uint64_t>::max() -
                    (segment.virtual_address + segment.memory_size)) {
            return {std::nullopt, "rebased segment address overflows"};
        }
        segment.virtual_address += load_base;
    }

    for (const auto& relocation : image.relocations) {
        if (relocation.type != kX86_64RelativeRelocation ||
            relocation.symbol_index != 0) {
            return {std::nullopt,
                    "only symbol-free R_X86_64_RELATIVE relocations are supported"};
        }
        if (relocation.target_address >
            std::numeric_limits<std::uint64_t>::max() - load_base) {
            return {std::nullopt, "relocation target address overflows"};
        }

        const auto target_address = relocation.target_address + load_base;
        auto target_segment = std::find_if(
            mapped.segments.begin(),
            mapped.segments.end(),
            [target_address](const Elf64Segment& segment) {
                return target_address >= segment.virtual_address &&
                       target_address - segment.virtual_address <=
                           segment.memory_data.size() &&
                       sizeof(std::uint64_t) <= segment.memory_data.size() -
                           static_cast<std::size_t>(
                               target_address - segment.virtual_address);
            });
        if (target_segment == mapped.segments.end()) {
            return {std::nullopt,
                    "relocation target is outside a mapped loadable segment"};
        }

        std::uint64_t relocated_value = 0;
        if (!add_signed(load_base, relocation.addend, relocated_value)) {
            return {std::nullopt, "relative relocation value overflows"};
        }
        const auto target_offset = static_cast<std::size_t>(
            target_address - target_segment->virtual_address);
        for (std::size_t byte = 0; byte < sizeof(relocated_value); ++byte) {
            target_segment->memory_data[target_offset + byte] =
                static_cast<std::byte>((relocated_value >> (byte * 8)) & 0xff);
        }
    }

    return {std::move(mapped), {}};
}

} // namespace pcxps5
