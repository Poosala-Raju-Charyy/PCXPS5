#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pcxps5 {

enum class GuestGpuOpcode : std::uint32_t {
    ClearBuffer = 1,
    CopyBuffer = 2
};

struct GuestGpuCommand {
    GuestGpuOpcode opcode{GuestGpuOpcode::ClearBuffer};
    std::uint32_t destination_buffer{0};
    std::uint32_t source_buffer{0};
    std::uint64_t destination_offset{0};
    std::uint64_t source_offset{0};
    std::uint64_t size{0};
    std::uint32_t value{0};
};

struct GuestGpuCommandDecodeResult {
    std::optional<std::vector<GuestGpuCommand>> commands;
    std::string error;
};

[[nodiscard]] GuestGpuCommandDecodeResult decode_guest_gpu_commands(
    std::span<const std::byte> stream);

} // namespace pcxps5
