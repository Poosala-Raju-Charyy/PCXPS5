#include "pcxps5/vulkan_backend.h"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <vector>

namespace {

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

std::vector<std::byte> make_clear_and_copy_stream() {
    std::vector<std::byte> stream(8 + 2 * 48);
    stream[0] = std::byte{'P'};
    stream[1] = std::byte{'C'};
    stream[2] = std::byte{'X'};
    stream[3] = std::byte{'G'};
    write_u16(stream, 4, 1);
    write_u16(stream, 6, 2);

    constexpr std::size_t clear = 8;
    write_u32(stream, clear, 1);
    write_u32(stream, clear + 4, 1);
    write_u64(stream, clear + 32, 16);
    write_u32(stream, clear + 40, 0x11223344);

    constexpr std::size_t copy = 8 + 48;
    write_u32(stream, copy, 2);
    write_u32(stream, copy + 4, 2);
    write_u32(stream, copy + 8, 1);
    write_u64(stream, copy + 32, 16);
    return stream;
}

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

std::vector<std::uint32_t> read_spirv(const char* name) {
    const auto path = std::filesystem::path(PCXPS5_TEST_SHADER_DIR) / name;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    require(static_cast<bool>(file), "SPIR-V test fixture opens");
    const auto size = file.tellg();
    require(size > 0 && size % 4 == 0, "SPIR-V fixture has a valid size");
    std::vector<std::uint32_t> words(
        static_cast<std::size_t>(size) / sizeof(std::uint32_t));
    file.seekg(0);
    require(static_cast<bool>(file.read(
                reinterpret_cast<char*>(words.data()), size)),
            "SPIR-V test fixture reads");
    return words;
}

} // namespace

int main() {
    auto stream = make_clear_and_copy_stream();
    const auto decoded = pcxps5::decode_guest_gpu_commands(stream);
    require(decoded.commands.has_value() && decoded.commands->size() == 2,
            "guest clear/copy stream decodes");
    require(decoded.commands->front().value == 0x11223344,
            "clear value decodes");

    auto invalid_stream = stream;
    write_u16(invalid_stream, 4, 2);
    const auto unsupported_version =
        pcxps5::decode_guest_gpu_commands(invalid_stream);
    require(!unsupported_version.commands.has_value(),
            "unsupported command stream version is rejected");

    invalid_stream = stream;
    write_u64(invalid_stream, 8 + 16, 2);
    const auto unaligned_range =
        pcxps5::decode_guest_gpu_commands(invalid_stream);
    require(!unaligned_range.commands.has_value(),
            "unaligned clear range is rejected");

    pcxps5::VulkanBackend backend;
    const bool initialized = backend.initialize();
    if (backend.available() != initialized) {
        std::cerr << "Vulkan availability does not match initialization result\n";
        return EXIT_FAILURE;
    }

    if (!initialized && backend.error().empty()) {
        std::cerr << "Vulkan initialization failure did not provide a reason\n";
        return EXIT_FAILURE;
    }
    if (!initialized && std::getenv("PCXPS5_REQUIRE_VULKAN") != nullptr) {
        std::cerr << "Required Vulkan initialization failed: "
                  << backend.error() << '\n';
        return EXIT_FAILURE;
    }

    if (initialized) {
        require(backend.create_buffer(1, 16), "source buffer is created");
        require(backend.create_buffer(2, 16), "destination buffer is created");
        require(backend.execute_guest_commands(stream),
                "clear and copy commands execute");
        std::vector<std::byte> result(16);
        require(backend.read_buffer(2, 0, result),
                "translated output buffer can be read");
        for (std::size_t offset = 0; offset < result.size(); offset += 4) {
            require(result[offset] == std::byte{0x44} &&
                        result[offset + 1] == std::byte{0x33} &&
                        result[offset + 2] == std::byte{0x22} &&
                        result[offset + 3] == std::byte{0x11},
                    "Vulkan clear and copy preserve the pattern");
        }
        require(backend.destroy_buffer(1), "source buffer is released");
        require(backend.destroy_buffer(2), "destination buffer is released");

        for (std::uint32_t index = 0; index < 16; ++index) {
            const auto buffer_id = 100 + index;
            require(backend.create_buffer(buffer_id, 64 * 1024),
                    "pooled allocation can be reused");
            require(backend.destroy_buffer(buffer_id),
                    "pooled allocation is returned");
        }

        const auto compute_shader = read_spirv("compute_buffer_io.spv");
        require(backend.create_buffer(3, 16), "compute input is allocated");
        require(backend.create_buffer(4, 16), "compute output is allocated");
        const std::array<std::uint32_t, 4> inputs{1, 2, 3, 4};
        const std::array<std::uint32_t, 4> expected{3, 5, 7, 9};
        require(backend.write_buffer(
                    3, 0, std::as_bytes(std::span(inputs))),
                "compute input is uploaded");
        require(backend.create_compute_pipeline(5, compute_shader, 2),
                "SPIR-V compute pipeline is created");
        const std::array<std::uint32_t, 2> descriptors{3, 4};
        require(backend.dispatch_compute(5, descriptors, 4, 1, 1),
                "compute shader dispatches");
        std::array<std::uint32_t, 4> outputs{};
        require(backend.read_buffer(
                    4, 0, std::as_writable_bytes(std::span(outputs))),
                "compute output is read back");
        require(outputs == expected, "compute shader transforms buffer data");
        require(backend.destroy_compute_pipeline(5),
                "compute pipeline is released");
        require(backend.destroy_buffer(3), "compute input is released");
        require(backend.destroy_buffer(4), "compute output is released");

        const auto vertex_shader = read_spirv("offscreen_triangle.vert.spv");
        const auto fragment_shader = read_spirv("offscreen_triangle.frag.spv");
        require(backend.create_render_target(6, 64, 64),
                "offscreen RGBA target is created");
        require(backend.create_graphics_pipeline(
                    7, 6, vertex_shader, fragment_shader),
                "vertex and fragment shaders form a graphics pipeline");
        require(!backend.destroy_render_target(6),
                "active render target cannot be destroyed");
        require(backend.draw(7, 3), "offscreen triangle is rendered");
        std::vector<std::byte> pixels(64 * 64 * 4);
        require(backend.read_render_target(6, pixels),
                "render target is read back");
        bool has_colored_pixel = false;
        for (std::size_t index = 0; index < pixels.size(); index += 4) {
            if (pixels[index] != std::byte{0} ||
                pixels[index + 1] != std::byte{0} ||
                pixels[index + 2] != std::byte{0}) {
                has_colored_pixel = true;
                break;
            }
        }
        require(has_colored_pixel, "graphics shaders produce colored pixels");
        require(backend.destroy_graphics_pipeline(7),
                "graphics pipeline is released");
        require(backend.destroy_render_target(6),
                "render target is released");
    }

    return EXIT_SUCCESS;
}
