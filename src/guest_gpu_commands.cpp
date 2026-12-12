#include "pcxps5/guest_gpu_commands.h"

#include <array>
#include <limits>
#include <utility>

namespace pcxps5 {
namespace {

constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kCommandSize = 48;
constexpr std::uint16_t kVersion = 1;
constexpr std::uint16_t kMaximumCommandCount = 4096;
constexpr std::array<std::uint8_t, 4> kMagic{'P', 'C', 'X', 'G'};

bool read_u16(std::span<const std::byte> bytes,
              std::size_t offset,
              std::uint16_t& value) {
    if (offset > bytes.size() || bytes.size() - offset < 2) {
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
    if (offset > bytes.size() || bytes.size() - offset < 4) {
        return false;
    }
    value = 0;
    for (std::size_t index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(
                     std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return true;
}

bool read_u64(std::span<const std::byte> bytes,
              std::size_t offset,
              std::uint64_t& value) {
    if (offset > bytes.size() || bytes.size() - offset < 8) {
        return false;
    }
    value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(
                     std::to_integer<std::uint8_t>(bytes[offset + index]))
                 << (index * 8);
    }
    return true;
}

GuestGpuCommandDecodeResult failure(const char* message) {
    return {std::nullopt, message};
}

} // namespace

GuestGpuCommandDecodeResult decode_guest_gpu_commands(
    std::span<const std::byte> stream) {
    if (stream.size() < kHeaderSize) {
        return failure("guest GPU command stream is shorter than its header");
    }
    for (std::size_t index = 0; index < kMagic.size(); ++index) {
        if (std::to_integer<std::uint8_t>(stream[index]) != kMagic[index]) {
            return failure("guest GPU command stream has invalid magic");
        }
    }

    std::uint16_t version = 0;
    std::uint16_t command_count = 0;
    if (!read_u16(stream, 4, version) ||
        !read_u16(stream, 6, command_count)) {
        return failure("guest GPU command header is truncated");
    }
    if (version != kVersion) {
        return failure("unsupported guest GPU command stream version");
    }
    if (command_count > kMaximumCommandCount) {
        return failure("guest GPU command stream contains too many commands");
    }
    if (command_count >
        (std::numeric_limits<std::size_t>::max() - kHeaderSize) /
            kCommandSize) {
        return failure("guest GPU command stream size overflows");
    }
    const auto expected_size =
        kHeaderSize + static_cast<std::size_t>(command_count) * kCommandSize;
    if (stream.size() != expected_size) {
        return failure("guest GPU command stream has an invalid length");
    }

    std::vector<GuestGpuCommand> commands;
    commands.reserve(command_count);
    for (std::size_t index = 0; index < command_count; ++index) {
        const auto offset = kHeaderSize + index * kCommandSize;
        std::uint32_t opcode = 0;
        std::uint32_t destination_buffer = 0;
        std::uint32_t source_buffer = 0;
        std::uint32_t reserved0 = 0;
        std::uint32_t value = 0;
        std::uint32_t reserved1 = 0;
        GuestGpuCommand command;
        if (!read_u32(stream, offset, opcode) ||
            !read_u32(stream, offset + 4, destination_buffer) ||
            !read_u32(stream, offset + 8, source_buffer) ||
            !read_u32(stream, offset + 12, reserved0) ||
            !read_u64(stream, offset + 16, command.destination_offset) ||
            !read_u64(stream, offset + 24, command.source_offset) ||
            !read_u64(stream, offset + 32, command.size) ||
            !read_u32(stream, offset + 40, value) ||
            !read_u32(stream, offset + 44, reserved1)) {
            return failure("guest GPU command is truncated");
        }
        if (reserved0 != 0 || reserved1 != 0) {
            return failure("guest GPU command reserved fields must be zero");
        }
        command.destination_buffer = destination_buffer;
        command.source_buffer = source_buffer;
        command.value = value;

        if (opcode == static_cast<std::uint32_t>(GuestGpuOpcode::ClearBuffer)) {
            command.opcode = GuestGpuOpcode::ClearBuffer;
            if (source_buffer != 0 || command.source_offset != 0) {
                return failure("clear-buffer command has invalid unused fields");
            }
            if (command.size == 0 || command.destination_offset % 4 != 0 ||
                command.size % 4 != 0) {
                return failure("clear-buffer range must be nonempty and 4-byte aligned");
            }
        } else if (opcode == static_cast<std::uint32_t>(
                                 GuestGpuOpcode::CopyBuffer)) {
            command.opcode = GuestGpuOpcode::CopyBuffer;
            if (value != 0 || command.size == 0 ||
                command.destination_offset % 4 != 0 ||
                command.source_offset % 4 != 0 || command.size % 4 != 0) {
                return failure("copy-buffer range must be nonempty and 4-byte aligned");
            }
        } else {
            return failure("unknown guest GPU command opcode");
        }
        commands.push_back(command);
    }

    return {std::move(commands), {}};
}

} // namespace pcxps5
