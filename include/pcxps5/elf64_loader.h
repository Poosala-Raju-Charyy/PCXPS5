#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pcxps5 {

struct Elf64Segment {
    std::uint64_t virtual_address{0};
    std::uint64_t file_size{0};
    std::uint64_t memory_size{0};
    std::uint64_t alignment{0};
    std::uint64_t file_offset{0};
    std::uint32_t flags{0};
    std::vector<std::byte> memory_data;
};

struct Elf64Image {
    std::uint64_t entry_point{0};
    bool position_independent{false};
    std::vector<Elf64Segment> segments;
};

struct Elf64LoadResult {
    std::optional<Elf64Image> image;
    std::string error;
};

[[nodiscard]] Elf64LoadResult load_elf64_image(
    std::span<const std::byte> file_data);
[[nodiscard]] Elf64LoadResult load_elf64_file(
    const std::filesystem::path& path);

} // namespace pcxps5
