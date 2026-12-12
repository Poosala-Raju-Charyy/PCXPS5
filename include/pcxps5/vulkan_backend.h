#pragma once

#include "pcxps5/guest_gpu_commands.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace pcxps5 {

class VulkanBackend {
public:
    VulkanBackend();
    ~VulkanBackend();

    VulkanBackend(const VulkanBackend&) = delete;
    VulkanBackend& operator=(const VulkanBackend&) = delete;
    VulkanBackend(VulkanBackend&&) = delete;
    VulkanBackend& operator=(VulkanBackend&&) = delete;

    [[nodiscard]] bool initialize();
    [[nodiscard]] bool available() const noexcept;
    [[nodiscard]] const std::string& error() const noexcept;
    [[nodiscard]] bool create_buffer(std::uint32_t id, std::uint64_t size);
    [[nodiscard]] bool destroy_buffer(std::uint32_t id);
    [[nodiscard]] bool write_buffer(
        std::uint32_t id,
        std::uint64_t offset,
        std::span<const std::byte> data);
    [[nodiscard]] bool read_buffer(
        std::uint32_t id,
        std::uint64_t offset,
        std::span<std::byte> data);
    [[nodiscard]] bool execute_guest_commands(
        std::span<const std::byte> stream);
    [[nodiscard]] bool create_compute_pipeline(
        std::uint32_t id,
        std::span<const std::uint32_t> spirv,
        std::uint32_t storage_buffer_count);
    [[nodiscard]] bool destroy_compute_pipeline(std::uint32_t id);
    [[nodiscard]] bool dispatch_compute(
        std::uint32_t pipeline_id,
        std::span<const std::uint32_t> storage_buffer_ids,
        std::uint32_t group_count_x,
        std::uint32_t group_count_y,
        std::uint32_t group_count_z);
    [[nodiscard]] bool create_render_target(
        std::uint32_t id,
        std::uint32_t width,
        std::uint32_t height);
    [[nodiscard]] bool destroy_render_target(std::uint32_t id);
    [[nodiscard]] bool create_graphics_pipeline(
        std::uint32_t id,
        std::uint32_t render_target_id,
        std::span<const std::uint32_t> vertex_spirv,
        std::span<const std::uint32_t> fragment_spirv);
    [[nodiscard]] bool destroy_graphics_pipeline(std::uint32_t id);
    [[nodiscard]] bool draw(
        std::uint32_t pipeline_id,
        std::uint32_t vertex_count,
        std::uint32_t instance_count = 1);
    [[nodiscard]] bool read_render_target(
        std::uint32_t id,
        std::span<std::byte> rgba8_data);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pcxps5
