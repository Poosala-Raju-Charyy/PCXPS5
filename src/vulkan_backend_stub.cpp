#include "pcxps5/vulkan_backend.h"

namespace pcxps5 {

struct VulkanBackend::Impl {
    std::string error{"PCXPS5 was built without Vulkan 1.3 development files"};
};

VulkanBackend::VulkanBackend() : impl_(std::make_unique<Impl>()) {}
VulkanBackend::~VulkanBackend() = default;

bool VulkanBackend::initialize() {
    return false;
}

bool VulkanBackend::available() const noexcept {
    return false;
}

const std::string& VulkanBackend::error() const noexcept {
    return impl_->error;
}

bool VulkanBackend::create_buffer(std::uint32_t, std::uint64_t) {
    return false;
}

bool VulkanBackend::destroy_buffer(std::uint32_t) {
    return false;
}

bool VulkanBackend::write_buffer(
    std::uint32_t,
    std::uint64_t,
    std::span<const std::byte>) {
    return false;
}

bool VulkanBackend::read_buffer(
    std::uint32_t,
    std::uint64_t,
    std::span<std::byte>) {
    return false;
}

bool VulkanBackend::execute_guest_commands(std::span<const std::byte>) {
    return false;
}

bool VulkanBackend::create_compute_pipeline(
    std::uint32_t,
    std::span<const std::uint32_t>,
    std::uint32_t) {
    return false;
}

bool VulkanBackend::destroy_compute_pipeline(std::uint32_t) {
    return false;
}

bool VulkanBackend::dispatch_compute(
    std::uint32_t,
    std::span<const std::uint32_t>,
    std::uint32_t,
    std::uint32_t,
    std::uint32_t) {
    return false;
}

bool VulkanBackend::create_render_target(
    std::uint32_t,
    std::uint32_t,
    std::uint32_t) {
    return false;
}

bool VulkanBackend::destroy_render_target(std::uint32_t) {
    return false;
}

bool VulkanBackend::create_graphics_pipeline(
    std::uint32_t,
    std::uint32_t,
    std::span<const std::uint32_t>,
    std::span<const std::uint32_t>) {
    return false;
}

bool VulkanBackend::destroy_graphics_pipeline(std::uint32_t) {
    return false;
}

bool VulkanBackend::draw(std::uint32_t, std::uint32_t, std::uint32_t) {
    return false;
}

bool VulkanBackend::read_render_target(
    std::uint32_t,
    std::span<std::byte>) {
    return false;
}

} // namespace pcxps5
