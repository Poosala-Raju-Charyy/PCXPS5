#include "pcxps5/vulkan_backend.h"

#include <vulkan/vulkan.h>

#include <vector>

namespace pcxps5 {

struct VulkanBackend::Impl {
    VkInstance instance{VK_NULL_HANDLE};
    VkPhysicalDevice physical_device{VK_NULL_HANDLE};
    VkDevice device{VK_NULL_HANDLE};
    VkQueue graphics_queue{VK_NULL_HANDLE};
    std::uint32_t graphics_queue_family{0};
    std::string error;

    ~Impl() {
        if (device != VK_NULL_HANDLE) {
            vkDestroyDevice(device, nullptr);
        }
        if (instance != VK_NULL_HANDLE) {
            vkDestroyInstance(instance, nullptr);
        }
    }
};

VulkanBackend::VulkanBackend() : impl_(std::make_unique<Impl>()) {}
VulkanBackend::~VulkanBackend() = default;

bool VulkanBackend::initialize() {
    if (impl_->device != VK_NULL_HANDLE) {
        return true;
    }
    if (impl_->instance != VK_NULL_HANDLE) {
        return false;
    }

    std::uint32_t loader_version = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion(&loader_version) != VK_SUCCESS ||
        loader_version < VK_API_VERSION_1_3) {
        impl_->error = "Vulkan 1.3 loader is unavailable";
        return false;
    }

    VkApplicationInfo application_info{};
    application_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    application_info.pApplicationName = "PCXPS5";
    application_info.applicationVersion = VK_MAKE_API_VERSION(0, 0, 1, 0);
    application_info.pEngineName = "PCXPS5";
    application_info.engineVersion = VK_MAKE_API_VERSION(0, 0, 1, 0);
    application_info.apiVersion = VK_API_VERSION_1_3;

    VkInstanceCreateInfo instance_info{};
    instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instance_info.pApplicationInfo = &application_info;

    VkResult result = vkCreateInstance(&instance_info, nullptr, &impl_->instance);
    if (result != VK_SUCCESS) {
        impl_->error = "vkCreateInstance failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    std::uint32_t physical_device_count = 0;
    result = vkEnumeratePhysicalDevices(
        impl_->instance, &physical_device_count, nullptr);
    if (result != VK_SUCCESS || physical_device_count == 0) {
        impl_->error = "No Vulkan physical device is available";
        return false;
    }

    std::vector<VkPhysicalDevice> physical_devices(physical_device_count);
    result = vkEnumeratePhysicalDevices(
        impl_->instance, &physical_device_count, physical_devices.data());
    if (result != VK_SUCCESS) {
        impl_->error = "vkEnumeratePhysicalDevices failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    for (const auto physical_device : physical_devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical_device, &properties);
        if (properties.apiVersion < VK_API_VERSION_1_3) {
            continue;
        }

        std::uint32_t queue_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(
            physical_device, &queue_count, nullptr);
        std::vector<VkQueueFamilyProperties> queue_families(queue_count);
        vkGetPhysicalDeviceQueueFamilyProperties(
            physical_device, &queue_count, queue_families.data());

        for (std::uint32_t index = 0; index < queue_count; ++index) {
            if ((queue_families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                impl_->physical_device = physical_device;
                impl_->graphics_queue_family = index;
                break;
            }
        }
        if (impl_->physical_device != VK_NULL_HANDLE) {
            break;
        }
    }

    if (impl_->physical_device == VK_NULL_HANDLE) {
        impl_->error = "No Vulkan 1.3 graphics-capable device is available";
        return false;
    }

    constexpr float queue_priority = 1.0F;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = impl_->graphics_queue_family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &queue_priority;

    VkDeviceCreateInfo device_info{};
    device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_info.queueCreateInfoCount = 1;
    device_info.pQueueCreateInfos = &queue_info;

    result = vkCreateDevice(
        impl_->physical_device, &device_info, nullptr, &impl_->device);
    if (result != VK_SUCCESS) {
        impl_->error = "vkCreateDevice failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    vkGetDeviceQueue(
        impl_->device, impl_->graphics_queue_family, 0, &impl_->graphics_queue);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::available() const noexcept {
    return impl_->device != VK_NULL_HANDLE;
}

const std::string& VulkanBackend::error() const noexcept {
    return impl_->error;
}

} // namespace pcxps5
