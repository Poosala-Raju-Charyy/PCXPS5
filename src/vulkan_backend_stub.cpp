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

} // namespace pcxps5
