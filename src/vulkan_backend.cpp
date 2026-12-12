#include "pcxps5/vulkan_backend.h"

#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>
#include <unordered_map>
#include <vector>

namespace pcxps5 {

struct VulkanBackend::Impl {
    VkInstance instance{VK_NULL_HANDLE};
    VkPhysicalDevice physical_device{VK_NULL_HANDLE};
    VkDevice device{VK_NULL_HANDLE};
    VkQueue graphics_queue{VK_NULL_HANDLE};
    VkCommandPool command_pool{VK_NULL_HANDLE};
    std::uint32_t graphics_queue_family{0};
    VkPhysicalDeviceProperties device_properties{};
    struct FreeRange {
        VkDeviceSize offset{0};
        VkDeviceSize size{0};
    };
    struct MemoryBlock {
        VkDeviceMemory memory{VK_NULL_HANDLE};
        VkDeviceSize size{0};
        std::uint32_t memory_type{0};
        void* mapped{nullptr};
        std::vector<FreeRange> free_ranges;
    };
    struct MemoryAllocation {
        std::size_t block_index{0};
        VkDeviceSize offset{0};
        VkDeviceSize size{0};
        void* mapped{nullptr};
    };
    struct Buffer {
        VkBuffer handle{VK_NULL_HANDLE};
        VkDeviceSize size{0};
        MemoryAllocation allocation;
        void* mapped{nullptr};
    };
    struct ComputePipeline {
        VkDescriptorSetLayout descriptor_layout{VK_NULL_HANDLE};
        VkPipelineLayout layout{VK_NULL_HANDLE};
        VkPipeline pipeline{VK_NULL_HANDLE};
        VkDescriptorPool descriptor_pool{VK_NULL_HANDLE};
        std::uint32_t storage_buffer_count{0};
    };
    struct RenderTarget {
        VkImage image{VK_NULL_HANDLE};
        MemoryAllocation allocation;
        VkImageView view{VK_NULL_HANDLE};
        VkRenderPass render_pass{VK_NULL_HANDLE};
        VkFramebuffer framebuffer{VK_NULL_HANDLE};
        Buffer readback;
        std::uint32_t width{0};
        std::uint32_t height{0};
        bool rendered{false};
    };
    struct GraphicsPipeline {
        VkPipelineLayout layout{VK_NULL_HANDLE};
        VkPipeline pipeline{VK_NULL_HANDLE};
        std::uint32_t render_target_id{0};
    };
    std::vector<MemoryBlock> memory_blocks;
    std::unordered_map<std::uint32_t, Buffer> buffers;
    std::unordered_map<std::uint32_t, ComputePipeline> compute_pipelines;
    std::unordered_map<std::uint32_t, RenderTarget> render_targets;
    std::unordered_map<std::uint32_t, GraphicsPipeline> graphics_pipelines;
    std::string error;

    std::optional<MemoryAllocation> allocate_memory(
        const VkMemoryRequirements& requirements,
        VkMemoryPropertyFlags required_properties) {
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical_device, &properties);
        std::uint32_t memory_type = properties.memoryTypeCount;
        for (std::uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
            if ((requirements.memoryTypeBits & (1U << index)) != 0 &&
                (properties.memoryTypes[index].propertyFlags &
                 required_properties) == required_properties) {
                memory_type = index;
                break;
            }
        }
        if (memory_type == properties.memoryTypeCount) {
            error = "no compatible Vulkan memory type is available";
            return std::nullopt;
        }

        const auto reserve_range = [&](std::size_t block_index)
            -> std::optional<MemoryAllocation> {
            auto& block = memory_blocks[block_index];
            for (std::size_t index = 0; index < block.free_ranges.size(); ++index) {
                const auto range = block.free_ranges[index];
                const auto remainder = range.offset % requirements.alignment;
                const auto aligned_offset = remainder == 0
                    ? range.offset
                    : range.offset + requirements.alignment - remainder;
                if (aligned_offset < range.offset ||
                    aligned_offset - range.offset > range.size ||
                    requirements.size > range.size - (aligned_offset - range.offset)) {
                    continue;
                }
                const auto prefix = aligned_offset - range.offset;
                const auto suffix = range.size - prefix - requirements.size;
                block.free_ranges.erase(block.free_ranges.begin() +
                                        static_cast<std::ptrdiff_t>(index));
                if (suffix != 0) {
                    block.free_ranges.insert(
                        block.free_ranges.begin() +
                            static_cast<std::ptrdiff_t>(index),
                        {aligned_offset + requirements.size, suffix});
                }
                if (prefix != 0) {
                    block.free_ranges.insert(
                        block.free_ranges.begin() +
                            static_cast<std::ptrdiff_t>(index),
                        {range.offset, prefix});
                }
                void* mapped = block.mapped == nullptr
                    ? nullptr
                    : static_cast<std::byte*>(block.mapped) + aligned_offset;
                return MemoryAllocation{
                    block_index, aligned_offset, requirements.size, mapped};
            }
            return std::nullopt;
        };

        for (std::size_t index = 0; index < memory_blocks.size(); ++index) {
            if (memory_blocks[index].memory_type == memory_type) {
                if (auto allocation = reserve_range(index)) {
                    return allocation;
                }
            }
        }

        constexpr VkDeviceSize kBlockSize = 16U * 1024U * 1024U;
        const auto block_size = std::max(requirements.size, kBlockSize);
        VkMemoryAllocateInfo allocation_info{};
        allocation_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocation_info.allocationSize = block_size;
        allocation_info.memoryTypeIndex = memory_type;
        MemoryBlock block;
        block.size = block_size;
        block.memory_type = memory_type;
        VkResult result = vkAllocateMemory(
            device, &allocation_info, nullptr, &block.memory);
        if (result != VK_SUCCESS) {
            error = "vkAllocateMemory failed with VkResult " +
                    std::to_string(result);
            return std::nullopt;
        }
        if ((properties.memoryTypes[memory_type].propertyFlags &
             VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
            result = vkMapMemory(device, block.memory, 0, block_size, 0,
                                 &block.mapped);
            if (result != VK_SUCCESS) {
                vkFreeMemory(device, block.memory, nullptr);
                error = "vkMapMemory failed with VkResult " +
                        std::to_string(result);
                return std::nullopt;
            }
        }
        if (block_size > requirements.size) {
            block.free_ranges.push_back(
                {requirements.size, block_size - requirements.size});
        }
        memory_blocks.push_back(std::move(block));
        auto& stored_block = memory_blocks.back();
        void* mapped = stored_block.mapped;
        return MemoryAllocation{memory_blocks.size() - 1, 0,
                                requirements.size, mapped};
    }

    void release_memory(const MemoryAllocation& allocation) {
        if (allocation.size == 0 || allocation.block_index >= memory_blocks.size()) {
            return;
        }
        auto& ranges = memory_blocks[allocation.block_index].free_ranges;
        ranges.push_back({allocation.offset, allocation.size});
        std::sort(ranges.begin(), ranges.end(),
                  [](const FreeRange& left, const FreeRange& right) {
                      return left.offset < right.offset;
                  });
        std::vector<FreeRange> merged;
        for (const auto& range : ranges) {
            if (!merged.empty() &&
                merged.back().offset + merged.back().size == range.offset) {
                merged.back().size += range.size;
            } else {
                merged.push_back(range);
            }
        }
        ranges = std::move(merged);
    }

    bool create_raw_buffer(VkDeviceSize size,
                           VkBufferUsageFlags usage,
                           VkMemoryPropertyFlags properties,
                           Buffer& buffer) {
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = size;
        info.usage = usage;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VkResult result = vkCreateBuffer(device, &info, nullptr, &buffer.handle);
        if (result != VK_SUCCESS) {
            error = "vkCreateBuffer failed with VkResult " +
                    std::to_string(result);
            return false;
        }
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer.handle, &requirements);
        const auto allocation = allocate_memory(requirements, properties);
        if (!allocation) {
            vkDestroyBuffer(device, buffer.handle, nullptr);
            buffer.handle = VK_NULL_HANDLE;
            return false;
        }
        buffer.allocation = *allocation;
        buffer.size = size;
        buffer.mapped = allocation->mapped;
        auto& block = memory_blocks[allocation->block_index];
        result = vkBindBufferMemory(
            device, buffer.handle, block.memory, allocation->offset);
        if (result != VK_SUCCESS) {
            vkDestroyBuffer(device, buffer.handle, nullptr);
            release_memory(*allocation);
            buffer.handle = VK_NULL_HANDLE;
            error = "vkBindBufferMemory failed with VkResult " +
                    std::to_string(result);
            return false;
        }
        return true;
    }

    ~Impl() {
        if (device != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device);
            for (const auto& [id, pipeline] : graphics_pipelines) {
                (void)id;
                vkDestroyPipeline(device, pipeline.pipeline, nullptr);
                vkDestroyPipelineLayout(device, pipeline.layout, nullptr);
            }
            for (const auto& [id, pipeline] : compute_pipelines) {
                (void)id;
                vkDestroyPipeline(device, pipeline.pipeline, nullptr);
                vkDestroyPipelineLayout(device, pipeline.layout, nullptr);
                vkDestroyDescriptorPool(device, pipeline.descriptor_pool, nullptr);
                vkDestroyDescriptorSetLayout(
                    device, pipeline.descriptor_layout, nullptr);
            }
            for (auto& [id, target] : render_targets) {
                (void)id;
                if (target.readback.handle != VK_NULL_HANDLE) {
                    vkDestroyBuffer(device, target.readback.handle, nullptr);
                }
                if (target.framebuffer != VK_NULL_HANDLE) {
                    vkDestroyFramebuffer(device, target.framebuffer, nullptr);
                }
                if (target.render_pass != VK_NULL_HANDLE) {
                    vkDestroyRenderPass(device, target.render_pass, nullptr);
                }
                if (target.view != VK_NULL_HANDLE) {
                    vkDestroyImageView(device, target.view, nullptr);
                }
                if (target.image != VK_NULL_HANDLE) {
                    vkDestroyImage(device, target.image, nullptr);
                }
            }
            for (auto& [id, buffer] : buffers) {
                (void)id;
                if (buffer.handle != VK_NULL_HANDLE) {
                    vkDestroyBuffer(device, buffer.handle, nullptr);
                }
            }
            if (command_pool != VK_NULL_HANDLE) {
                vkDestroyCommandPool(device, command_pool, nullptr);
            }
            for (auto& block : memory_blocks) {
                if (block.mapped != nullptr) {
                    vkUnmapMemory(device, block.memory);
                }
                vkFreeMemory(device, block.memory, nullptr);
            }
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
    if (impl_->command_pool != VK_NULL_HANDLE) {
        return true;
    }
    if (impl_->instance != VK_NULL_HANDLE || impl_->device != VK_NULL_HANDLE) {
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
            constexpr auto required_queue_flags =
                VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
            if ((queue_families[index].queueFlags & required_queue_flags) ==
                required_queue_flags) {
                impl_->physical_device = physical_device;
                impl_->device_properties = properties;
                impl_->graphics_queue_family = index;
                break;
            }
        }
        if (impl_->physical_device != VK_NULL_HANDLE) {
            break;
        }
    }

    if (impl_->physical_device == VK_NULL_HANDLE) {
        impl_->error =
            "No Vulkan 1.3 graphics-and-compute-capable device is available";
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
    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool_info.queueFamilyIndex = impl_->graphics_queue_family;
    result = vkCreateCommandPool(
        impl_->device, &pool_info, nullptr, &impl_->command_pool);
    if (result != VK_SUCCESS) {
        impl_->error = "vkCreateCommandPool failed with VkResult " +
                       std::to_string(result);
        return false;
    }
    impl_->error.clear();
    return true;
}

bool VulkanBackend::available() const noexcept {
    return impl_->command_pool != VK_NULL_HANDLE;
}

const std::string& VulkanBackend::error() const noexcept {
    return impl_->error;
}

bool VulkanBackend::create_buffer(std::uint32_t id, std::uint64_t size) {
    if (!available()) {
        impl_->error = "Vulkan backend is not initialized";
        return false;
    }
    if (id == 0 || size == 0) {
        impl_->error = "buffer ID and size must be nonzero and addressable";
        return false;
    }
    if (impl_->buffers.contains(id)) {
        impl_->error = "buffer ID is already in use";
        return false;
    }

    Impl::Buffer buffer;
    constexpr VkBufferUsageFlags usage =
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
        VK_BUFFER_USAGE_TRANSFER_DST_BIT |
        VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    constexpr VkMemoryPropertyFlags memory_properties =
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (!impl_->create_raw_buffer(
            static_cast<VkDeviceSize>(size),
            usage,
            memory_properties,
            buffer)) {
        return false;
    }

    impl_->buffers.emplace(id, buffer);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::destroy_buffer(std::uint32_t id) {
    const auto buffer = impl_->buffers.find(id);
    if (buffer == impl_->buffers.end()) {
        impl_->error = "Vulkan buffer does not exist";
        return false;
    }
    if (vkQueueWaitIdle(impl_->graphics_queue) != VK_SUCCESS) {
        impl_->error = "vkQueueWaitIdle failed before buffer destruction";
        return false;
    }
    vkDestroyBuffer(impl_->device, buffer->second.handle, nullptr);
    impl_->release_memory(buffer->second.allocation);
    impl_->buffers.erase(buffer);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::write_buffer(
    std::uint32_t id,
    std::uint64_t offset,
    std::span<const std::byte> data) {
    const auto buffer = impl_->buffers.find(id);
    if (!available() || buffer == impl_->buffers.end()) {
        impl_->error = "Vulkan buffer does not exist or backend is unavailable";
        return false;
    }
    if (offset > buffer->second.size ||
        data.size() > buffer->second.size - offset) {
        impl_->error = "buffer write is outside the allocated range";
        return false;
    }
    if (data.empty()) {
        impl_->error.clear();
        return true;
    }
    std::memcpy(
        static_cast<std::byte*>(buffer->second.mapped) + offset,
        data.data(),
        data.size());
    impl_->error.clear();
    return true;
}

bool VulkanBackend::read_buffer(
    std::uint32_t id,
    std::uint64_t offset,
    std::span<std::byte> data) {
    const auto buffer = impl_->buffers.find(id);
    if (!available() || buffer == impl_->buffers.end()) {
        impl_->error = "Vulkan buffer does not exist or backend is unavailable";
        return false;
    }
    if (offset > buffer->second.size ||
        data.size() > buffer->second.size - offset) {
        impl_->error = "buffer read is outside the allocated range";
        return false;
    }
    if (data.empty()) {
        impl_->error.clear();
        return true;
    }
    if (vkQueueWaitIdle(impl_->graphics_queue) != VK_SUCCESS) {
        impl_->error = "vkQueueWaitIdle failed before buffer readback";
        return false;
    }
    std::memcpy(
        data.data(),
        static_cast<const std::byte*>(buffer->second.mapped) + offset,
        data.size());
    impl_->error.clear();
    return true;
}

bool VulkanBackend::execute_guest_commands(
    std::span<const std::byte> stream) {
    if (!available()) {
        impl_->error = "Vulkan backend is not initialized";
        return false;
    }
    const auto decoded = decode_guest_gpu_commands(stream);
    if (!decoded.commands) {
        impl_->error = decoded.error;
        return false;
    }

    for (const auto& command : *decoded.commands) {
        const auto destination = impl_->buffers.find(command.destination_buffer);
        if (destination == impl_->buffers.end() ||
            command.destination_offset > destination->second.size ||
            command.size > destination->second.size -
                               command.destination_offset) {
            impl_->error = "guest GPU command destination is outside its buffer";
            return false;
        }
        if (command.opcode == GuestGpuOpcode::CopyBuffer) {
            const auto source = impl_->buffers.find(command.source_buffer);
            if (source == impl_->buffers.end() ||
                command.source_offset > source->second.size ||
                command.size > source->second.size - command.source_offset) {
                impl_->error = "guest GPU command source is outside its buffer";
                return false;
            }
            if (command.source_buffer == command.destination_buffer &&
                command.source_offset < command.destination_offset + command.size &&
                command.destination_offset < command.source_offset + command.size) {
                impl_->error = "overlapping same-buffer copies are not supported";
                return false;
            }
        }
    }
    if (decoded.commands->empty()) {
        impl_->error.clear();
        return true;
    }

    VkCommandBufferAllocateInfo allocation_info{};
    allocation_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation_info.commandPool = impl_->command_pool;
    allocation_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation_info.commandBufferCount = 1;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    VkResult result = vkAllocateCommandBuffers(
        impl_->device, &allocation_info, &command_buffer);
    if (result != VK_SUCCESS) {
        impl_->error = "vkAllocateCommandBuffers failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(command_buffer, &begin_info);
    if (result != VK_SUCCESS) {
        vkFreeCommandBuffers(impl_->device, impl_->command_pool, 1, &command_buffer);
        impl_->error = "vkBeginCommandBuffer failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkMemoryBarrier host_write_barrier{};
    host_write_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host_write_barrier.srcAccessMask =
        VK_ACCESS_HOST_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT |
        VK_ACCESS_TRANSFER_WRITE_BIT;
    host_write_barrier.dstAccessMask =
        VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(
        command_buffer,
        VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
            VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        0,
        1,
        &host_write_barrier,
        0,
        nullptr,
        0,
        nullptr);

    for (const auto& command : *decoded.commands) {
        const auto& destination = impl_->buffers.at(command.destination_buffer);
        if (command.opcode == GuestGpuOpcode::ClearBuffer) {
            vkCmdFillBuffer(
                command_buffer,
                destination.handle,
                command.destination_offset,
                command.size,
                command.value);
        } else {
            const auto& source = impl_->buffers.at(command.source_buffer);
            const VkBufferCopy region{
                command.source_offset,
                command.destination_offset,
                command.size};
            vkCmdCopyBuffer(
                command_buffer,
                source.handle,
                destination.handle,
                1,
                &region);
        }

        VkMemoryBarrier transfer_barrier{};
        transfer_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        transfer_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        transfer_barrier.dstAccessMask =
            VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(
            command_buffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            0,
            1,
            &transfer_barrier,
            0,
            nullptr,
            0,
            nullptr);
    }

    VkMemoryBarrier host_read_barrier{};
    host_read_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    host_read_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host_read_barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(
        command_buffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_HOST_BIT,
        0,
        1,
        &host_read_barrier,
        0,
        nullptr,
        0,
        nullptr);

    result = vkEndCommandBuffer(command_buffer);
    if (result == VK_SUCCESS) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        result = vkQueueSubmit(
            impl_->graphics_queue, 1, &submit_info, VK_NULL_HANDLE);
    }
    if (result == VK_SUCCESS) {
        result = vkQueueWaitIdle(impl_->graphics_queue);
    }
    vkFreeCommandBuffers(impl_->device, impl_->command_pool, 1, &command_buffer);
    if (result != VK_SUCCESS) {
        impl_->error = "Vulkan guest command submission failed with VkResult " +
                       std::to_string(result);
        return false;
    }
    impl_->error.clear();
    return true;
}

bool VulkanBackend::create_compute_pipeline(
    std::uint32_t id,
    std::span<const std::uint32_t> spirv,
    std::uint32_t storage_buffer_count) {
    if (!available() || id == 0 || spirv.size() < 5 ||
        spirv.front() != 0x07230203U || storage_buffer_count == 0) {
        impl_->error = "compute pipeline requires a valid ID, SPIR-V module, and storage buffers";
        return false;
    }
    if (impl_->compute_pipelines.contains(id)) {
        impl_->error = "compute pipeline ID is already in use";
        return false;
    }
    if (storage_buffer_count >
        impl_->device_properties.limits.maxPerStageDescriptorStorageBuffers) {
        impl_->error = "compute pipeline requests too many storage buffers";
        return false;
    }

    Impl::ComputePipeline pipeline;
    pipeline.storage_buffer_count = storage_buffer_count;
    std::vector<VkDescriptorSetLayoutBinding> bindings(storage_buffer_count);
    for (std::uint32_t index = 0; index < storage_buffer_count; ++index) {
        bindings[index].binding = index;
        bindings[index].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        bindings[index].descriptorCount = 1;
        bindings[index].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo descriptor_layout_info{};
    descriptor_layout_info.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    descriptor_layout_info.bindingCount = storage_buffer_count;
    descriptor_layout_info.pBindings = bindings.data();
    VkResult result = vkCreateDescriptorSetLayout(
        impl_->device, &descriptor_layout_info, nullptr,
        &pipeline.descriptor_layout);
    if (result != VK_SUCCESS) {
        impl_->error = "vkCreateDescriptorSetLayout failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &pipeline.descriptor_layout;
    result = vkCreatePipelineLayout(
        impl_->device, &layout_info, nullptr, &pipeline.layout);
    if (result != VK_SUCCESS) {
        vkDestroyDescriptorSetLayout(
            impl_->device, pipeline.descriptor_layout, nullptr);
        impl_->error = "vkCreatePipelineLayout failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkDescriptorPoolSize pool_size{};
    pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    pool_size.descriptorCount = storage_buffer_count;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool_info.maxSets = 1;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    result = vkCreateDescriptorPool(
        impl_->device, &pool_info, nullptr, &pipeline.descriptor_pool);
    if (result != VK_SUCCESS) {
        vkDestroyPipelineLayout(impl_->device, pipeline.layout, nullptr);
        vkDestroyDescriptorSetLayout(
            impl_->device, pipeline.descriptor_layout, nullptr);
        impl_->error = "vkCreateDescriptorPool failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkShaderModuleCreateInfo shader_info{};
    shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    shader_info.codeSize = spirv.size_bytes();
    shader_info.pCode = spirv.data();
    VkShaderModule shader = VK_NULL_HANDLE;
    result = vkCreateShaderModule(
        impl_->device, &shader_info, nullptr, &shader);
    if (result != VK_SUCCESS) {
        vkDestroyDescriptorPool(impl_->device, pipeline.descriptor_pool, nullptr);
        vkDestroyPipelineLayout(impl_->device, pipeline.layout, nullptr);
        vkDestroyDescriptorSetLayout(
            impl_->device, pipeline.descriptor_layout, nullptr);
        impl_->error = "vkCreateShaderModule failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    stage.module = shader;
    stage.pName = "main";
    VkComputePipelineCreateInfo pipeline_info{};
    pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
    pipeline_info.stage = stage;
    pipeline_info.layout = pipeline.layout;
    result = vkCreateComputePipelines(
        impl_->device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr,
        &pipeline.pipeline);
    vkDestroyShaderModule(impl_->device, shader, nullptr);
    if (result != VK_SUCCESS) {
        vkDestroyDescriptorPool(impl_->device, pipeline.descriptor_pool, nullptr);
        vkDestroyPipelineLayout(impl_->device, pipeline.layout, nullptr);
        vkDestroyDescriptorSetLayout(
            impl_->device, pipeline.descriptor_layout, nullptr);
        impl_->error = "vkCreateComputePipelines failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    impl_->compute_pipelines.emplace(id, pipeline);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::destroy_compute_pipeline(std::uint32_t id) {
    const auto found = impl_->compute_pipelines.find(id);
    if (found == impl_->compute_pipelines.end()) {
        impl_->error = "compute pipeline does not exist";
        return false;
    }
    if (vkQueueWaitIdle(impl_->graphics_queue) != VK_SUCCESS) {
        impl_->error = "vkQueueWaitIdle failed before pipeline destruction";
        return false;
    }
    const auto& pipeline = found->second;
    vkDestroyPipeline(impl_->device, pipeline.pipeline, nullptr);
    vkDestroyPipelineLayout(impl_->device, pipeline.layout, nullptr);
    vkDestroyDescriptorPool(
        impl_->device, pipeline.descriptor_pool, nullptr);
    vkDestroyDescriptorSetLayout(
        impl_->device, pipeline.descriptor_layout, nullptr);
    impl_->compute_pipelines.erase(found);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::dispatch_compute(
    std::uint32_t pipeline_id,
    std::span<const std::uint32_t> storage_buffer_ids,
    std::uint32_t group_count_x,
    std::uint32_t group_count_y,
    std::uint32_t group_count_z) {
    const auto pipeline = impl_->compute_pipelines.find(pipeline_id);
    if (!available() || pipeline == impl_->compute_pipelines.end()) {
        impl_->error = "compute pipeline does not exist or Vulkan is unavailable";
        return false;
    }
    if (storage_buffer_ids.size() != pipeline->second.storage_buffer_count ||
        group_count_x == 0 || group_count_y == 0 || group_count_z == 0 ||
        group_count_x > impl_->device_properties.limits.maxComputeWorkGroupCount[0] ||
        group_count_y > impl_->device_properties.limits.maxComputeWorkGroupCount[1] ||
        group_count_z > impl_->device_properties.limits.maxComputeWorkGroupCount[2]) {
        impl_->error = "compute dispatch dimensions or descriptor count are invalid";
        return false;
    }

    std::vector<VkDescriptorBufferInfo> buffer_infos(storage_buffer_ids.size());
    std::vector<VkWriteDescriptorSet> writes(storage_buffer_ids.size());
    for (std::size_t index = 0; index < storage_buffer_ids.size(); ++index) {
        const auto buffer = impl_->buffers.find(storage_buffer_ids[index]);
        if (buffer == impl_->buffers.end() ||
            buffer->second.size >
                impl_->device_properties.limits.maxStorageBufferRange) {
            impl_->error = "compute storage buffer is missing or exceeds device limits";
            return false;
        }
        buffer_infos[index] = {
            buffer->second.handle, 0, buffer->second.size};
        writes[index].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[index].dstBinding = static_cast<std::uint32_t>(index);
        writes[index].descriptorCount = 1;
        writes[index].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[index].pBufferInfo = &buffer_infos[index];
    }

    VkDescriptorSetAllocateInfo descriptor_info{};
    descriptor_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    descriptor_info.descriptorPool = pipeline->second.descriptor_pool;
    descriptor_info.descriptorSetCount = 1;
    descriptor_info.pSetLayouts = &pipeline->second.descriptor_layout;
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    VkResult result = vkAllocateDescriptorSets(
        impl_->device, &descriptor_info, &descriptor_set);
    if (result != VK_SUCCESS) {
        impl_->error = "vkAllocateDescriptorSets failed with VkResult " +
                       std::to_string(result);
        return false;
    }
    for (auto& write : writes) {
        write.dstSet = descriptor_set;
    }
    vkUpdateDescriptorSets(
        impl_->device, static_cast<std::uint32_t>(writes.size()),
        writes.data(), 0, nullptr);

    VkCommandBufferAllocateInfo allocation_info{};
    allocation_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation_info.commandPool = impl_->command_pool;
    allocation_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation_info.commandBufferCount = 1;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    result = vkAllocateCommandBuffers(
        impl_->device, &allocation_info, &command_buffer);
    if (result == VK_SUCCESS) {
        VkCommandBufferBeginInfo begin_info{};
        begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        result = vkBeginCommandBuffer(command_buffer, &begin_info);
    }
    if (result == VK_SUCCESS) {
        VkMemoryBarrier host_write_barrier{};
        host_write_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        host_write_barrier.srcAccessMask =
            VK_ACCESS_HOST_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT |
            VK_ACCESS_TRANSFER_WRITE_BIT;
        host_write_barrier.dstAccessMask =
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(
            command_buffer,
            VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            0,
            1,
            &host_write_barrier,
            0,
            nullptr,
            0,
            nullptr);
        vkCmdBindPipeline(
            command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            pipeline->second.pipeline);
        vkCmdBindDescriptorSets(
            command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
            pipeline->second.layout, 0, 1, &descriptor_set, 0, nullptr);
        vkCmdDispatch(
            command_buffer, group_count_x, group_count_y, group_count_z);

        VkMemoryBarrier host_read_barrier{};
        host_read_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        host_read_barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        host_read_barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(
            command_buffer,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,
            0,
            1,
            &host_read_barrier,
            0,
            nullptr,
            0,
            nullptr);
        result = vkEndCommandBuffer(command_buffer);
    }
    if (result == VK_SUCCESS) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        result = vkQueueSubmit(
            impl_->graphics_queue, 1, &submit_info, VK_NULL_HANDLE);
    }
    if (result == VK_SUCCESS) {
        result = vkQueueWaitIdle(impl_->graphics_queue);
    }
    if (command_buffer != VK_NULL_HANDLE) {
        vkFreeCommandBuffers(
            impl_->device, impl_->command_pool, 1, &command_buffer);
    }
    vkFreeDescriptorSets(
        impl_->device, pipeline->second.descriptor_pool, 1, &descriptor_set);
    if (result != VK_SUCCESS) {
        impl_->error = "compute dispatch failed with VkResult " +
                       std::to_string(result);
        return false;
    }
    impl_->error.clear();
    return true;
}

bool VulkanBackend::create_render_target(
    std::uint32_t id,
    std::uint32_t width,
    std::uint32_t height) {
    if (!available() || id == 0 || width == 0 || height == 0 ||
        width > impl_->device_properties.limits.maxImageDimension2D ||
        height > impl_->device_properties.limits.maxImageDimension2D) {
        impl_->error = "render target ID or dimensions are invalid";
        return false;
    }
    if (impl_->render_targets.contains(id)) {
        impl_->error = "render target ID is already in use";
        return false;
    }

    Impl::RenderTarget target;
    target.width = width;
    target.height = height;
    const auto byte_count =
        static_cast<VkDeviceSize>(width) * height * 4U;
    VkImageCreateInfo image_info{};
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_info.extent = {width, height, 1};
    image_info.mipLevels = 1;
    image_info.arrayLayers = 1;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(
        impl_->device, &image_info, nullptr, &target.image);
    if (result != VK_SUCCESS) {
        impl_->error = "vkCreateImage failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkMemoryRequirements image_requirements{};
    vkGetImageMemoryRequirements(
        impl_->device, target.image, &image_requirements);
    const auto allocation = impl_->allocate_memory(
        image_requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!allocation) {
        vkDestroyImage(impl_->device, target.image, nullptr);
        return false;
    }
    target.allocation = *allocation;
    result = vkBindImageMemory(
        impl_->device,
        target.image,
        impl_->memory_blocks[allocation->block_index].memory,
        allocation->offset);
    if (result != VK_SUCCESS) {
        vkDestroyImage(impl_->device, target.image, nullptr);
        impl_->release_memory(*allocation);
        impl_->error = "vkBindImageMemory failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = target.image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = image_info.format;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.levelCount = 1;
    view_info.subresourceRange.layerCount = 1;
    result = vkCreateImageView(
        impl_->device, &view_info, nullptr, &target.view);
    if (result != VK_SUCCESS) {
        vkDestroyImage(impl_->device, target.image, nullptr);
        impl_->release_memory(*allocation);
        impl_->error = "vkCreateImageView failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkAttachmentDescription attachment{};
    attachment.format = image_info.format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachment.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkAttachmentReference color_reference{};
    color_reference.attachment = 0;
    color_reference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color_reference;
    const VkSubpassDependency dependencies[] = {
        {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
         VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0},
        {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         VK_ACCESS_TRANSFER_READ_BIT, 0}};
    VkRenderPassCreateInfo render_pass_info{};
    render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    render_pass_info.attachmentCount = 1;
    render_pass_info.pAttachments = &attachment;
    render_pass_info.subpassCount = 1;
    render_pass_info.pSubpasses = &subpass;
    render_pass_info.dependencyCount = 2;
    render_pass_info.pDependencies = dependencies;
    result = vkCreateRenderPass(
        impl_->device, &render_pass_info, nullptr, &target.render_pass);
    if (result != VK_SUCCESS) {
        vkDestroyImageView(impl_->device, target.view, nullptr);
        vkDestroyImage(impl_->device, target.image, nullptr);
        impl_->release_memory(*allocation);
        impl_->error = "vkCreateRenderPass failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkFramebufferCreateInfo framebuffer_info{};
    framebuffer_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebuffer_info.renderPass = target.render_pass;
    framebuffer_info.attachmentCount = 1;
    framebuffer_info.pAttachments = &target.view;
    framebuffer_info.width = width;
    framebuffer_info.height = height;
    framebuffer_info.layers = 1;
    result = vkCreateFramebuffer(
        impl_->device, &framebuffer_info, nullptr, &target.framebuffer);
    if (result != VK_SUCCESS) {
        vkDestroyRenderPass(impl_->device, target.render_pass, nullptr);
        vkDestroyImageView(impl_->device, target.view, nullptr);
        vkDestroyImage(impl_->device, target.image, nullptr);
        impl_->release_memory(*allocation);
        impl_->error = "vkCreateFramebuffer failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    if (!impl_->create_raw_buffer(
            byte_count,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            target.readback)) {
        vkDestroyFramebuffer(impl_->device, target.framebuffer, nullptr);
        vkDestroyRenderPass(impl_->device, target.render_pass, nullptr);
        vkDestroyImageView(impl_->device, target.view, nullptr);
        vkDestroyImage(impl_->device, target.image, nullptr);
        impl_->release_memory(*allocation);
        return false;
    }

    impl_->render_targets.emplace(id, target);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::destroy_render_target(std::uint32_t id) {
    const auto target = impl_->render_targets.find(id);
    if (target == impl_->render_targets.end()) {
        impl_->error = "render target does not exist";
        return false;
    }
    const auto pipeline_uses_target = std::find_if(
        impl_->graphics_pipelines.begin(),
        impl_->graphics_pipelines.end(),
        [id](const auto& entry) {
            return entry.second.render_target_id == id;
        });
    if (pipeline_uses_target != impl_->graphics_pipelines.end()) {
        impl_->error = "destroy graphics pipelines before their render target";
        return false;
    }
    if (vkQueueWaitIdle(impl_->graphics_queue) != VK_SUCCESS) {
        impl_->error = "vkQueueWaitIdle failed before render target destruction";
        return false;
    }
    auto& resource = target->second;
    vkDestroyBuffer(impl_->device, resource.readback.handle, nullptr);
    impl_->release_memory(resource.readback.allocation);
    vkDestroyFramebuffer(impl_->device, resource.framebuffer, nullptr);
    vkDestroyRenderPass(impl_->device, resource.render_pass, nullptr);
    vkDestroyImageView(impl_->device, resource.view, nullptr);
    vkDestroyImage(impl_->device, resource.image, nullptr);
    impl_->release_memory(resource.allocation);
    impl_->render_targets.erase(target);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::create_graphics_pipeline(
    std::uint32_t id,
    std::uint32_t render_target_id,
    std::span<const std::uint32_t> vertex_spirv,
    std::span<const std::uint32_t> fragment_spirv) {
    const auto target = impl_->render_targets.find(render_target_id);
    if (!available() || id == 0 || target == impl_->render_targets.end() ||
        vertex_spirv.size() < 5 || fragment_spirv.size() < 5 ||
        vertex_spirv.front() != 0x07230203U ||
        fragment_spirv.front() != 0x07230203U) {
        impl_->error = "graphics pipeline requires a target and valid vertex/fragment SPIR-V";
        return false;
    }
    if (impl_->graphics_pipelines.contains(id)) {
        impl_->error = "graphics pipeline ID is already in use";
        return false;
    }

    const auto create_shader = [this](std::span<const std::uint32_t> code,
                                      VkShaderModule& module) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = code.size_bytes();
        info.pCode = code.data();
        const auto result =
            vkCreateShaderModule(impl_->device, &info, nullptr, &module);
        if (result != VK_SUCCESS) {
            impl_->error = "vkCreateShaderModule failed with VkResult " +
                           std::to_string(result);
            return false;
        }
        return true;
    };

    VkShaderModule vertex = VK_NULL_HANDLE;
    VkShaderModule fragment = VK_NULL_HANDLE;
    if (!create_shader(vertex_spirv, vertex) ||
        !create_shader(fragment_spirv, fragment)) {
        if (vertex != VK_NULL_HANDLE) {
            vkDestroyShaderModule(impl_->device, vertex, nullptr);
        }
        return false;
    }

    Impl::GraphicsPipeline pipeline;
    pipeline.render_target_id = render_target_id;
    VkPipelineLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    VkResult result = vkCreatePipelineLayout(
        impl_->device, &layout_info, nullptr, &pipeline.layout);
    if (result != VK_SUCCESS) {
        vkDestroyShaderModule(impl_->device, fragment, nullptr);
        vkDestroyShaderModule(impl_->device, vertex, nullptr);
        impl_->error = "vkCreatePipelineLayout failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";
    VkPipelineVertexInputStateCreateInfo vertex_input{};
    vertex_input.sType =
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo input_assembly{};
    input_assembly.sType =
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{
        0.0F, 0.0F, static_cast<float>(target->second.width),
        static_cast<float>(target->second.height), 0.0F, 1.0F};
    VkRect2D scissor{{0, 0}, {target->second.width, target->second.height}};
    VkPipelineViewportStateCreateInfo viewport_state{};
    viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport_state.viewportCount = 1;
    viewport_state.pViewports = &viewport;
    viewport_state.scissorCount = 1;
    viewport_state.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.lineWidth = 1.0F;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType =
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState color_attachment{};
    color_attachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo color_blend{};
    color_blend.sType =
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    color_blend.attachmentCount = 1;
    color_blend.pAttachments = &color_attachment;
    VkGraphicsPipelineCreateInfo pipeline_info{};
    pipeline_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline_info.stageCount = 2;
    pipeline_info.pStages = stages;
    pipeline_info.pVertexInputState = &vertex_input;
    pipeline_info.pInputAssemblyState = &input_assembly;
    pipeline_info.pViewportState = &viewport_state;
    pipeline_info.pRasterizationState = &rasterization;
    pipeline_info.pMultisampleState = &multisample;
    pipeline_info.pColorBlendState = &color_blend;
    pipeline_info.layout = pipeline.layout;
    pipeline_info.renderPass = target->second.render_pass;
    pipeline_info.subpass = 0;
    result = vkCreateGraphicsPipelines(
        impl_->device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr,
        &pipeline.pipeline);
    vkDestroyShaderModule(impl_->device, fragment, nullptr);
    vkDestroyShaderModule(impl_->device, vertex, nullptr);
    if (result != VK_SUCCESS) {
        vkDestroyPipelineLayout(impl_->device, pipeline.layout, nullptr);
        impl_->error = "vkCreateGraphicsPipelines failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    impl_->graphics_pipelines.emplace(id, pipeline);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::destroy_graphics_pipeline(std::uint32_t id) {
    const auto found = impl_->graphics_pipelines.find(id);
    if (found == impl_->graphics_pipelines.end()) {
        impl_->error = "graphics pipeline does not exist";
        return false;
    }
    if (vkQueueWaitIdle(impl_->graphics_queue) != VK_SUCCESS) {
        impl_->error = "vkQueueWaitIdle failed before pipeline destruction";
        return false;
    }
    vkDestroyPipeline(impl_->device, found->second.pipeline, nullptr);
    vkDestroyPipelineLayout(impl_->device, found->second.layout, nullptr);
    impl_->graphics_pipelines.erase(found);
    impl_->error.clear();
    return true;
}

bool VulkanBackend::draw(
    std::uint32_t pipeline_id,
    std::uint32_t vertex_count,
    std::uint32_t instance_count) {
    const auto pipeline = impl_->graphics_pipelines.find(pipeline_id);
    if (!available() || pipeline == impl_->graphics_pipelines.end() ||
        vertex_count == 0 || instance_count == 0) {
        impl_->error = "graphics pipeline or draw dimensions are invalid";
        return false;
    }
    auto& target =
        impl_->render_targets.at(pipeline->second.render_target_id);
    VkCommandBufferAllocateInfo allocation_info{};
    allocation_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation_info.commandPool = impl_->command_pool;
    allocation_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation_info.commandBufferCount = 1;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    VkResult result = vkAllocateCommandBuffers(
        impl_->device, &allocation_info, &command_buffer);
    if (result != VK_SUCCESS) {
        impl_->error = "vkAllocateCommandBuffers failed with VkResult " +
                       std::to_string(result);
        return false;
    }

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(command_buffer, &begin_info);
    if (result == VK_SUCCESS) {
        VkClearValue clear{};
        clear.color = {{0.0F, 0.0F, 0.0F, 1.0F}};
        VkRenderPassBeginInfo render_pass_info{};
        render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        render_pass_info.renderPass = target.render_pass;
        render_pass_info.framebuffer = target.framebuffer;
        render_pass_info.renderArea = {{0, 0}, {target.width, target.height}};
        render_pass_info.clearValueCount = 1;
        render_pass_info.pClearValues = &clear;
        vkCmdBeginRenderPass(
            command_buffer, &render_pass_info, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindPipeline(
            command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipeline->second.pipeline);
        vkCmdDraw(command_buffer, vertex_count, instance_count, 0, 0);
        vkCmdEndRenderPass(command_buffer);

        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent = {target.width, target.height, 1};
        vkCmdCopyImageToBuffer(
            command_buffer,
            target.image,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            target.readback.handle,
            1,
            &copy);
        VkMemoryBarrier host_read_barrier{};
        host_read_barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        host_read_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host_read_barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(
            command_buffer,
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_HOST_BIT,
            0,
            1,
            &host_read_barrier,
            0,
            nullptr,
            0,
            nullptr);
        result = vkEndCommandBuffer(command_buffer);
    }
    if (result == VK_SUCCESS) {
        VkSubmitInfo submit_info{};
        submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit_info.commandBufferCount = 1;
        submit_info.pCommandBuffers = &command_buffer;
        result = vkQueueSubmit(
            impl_->graphics_queue, 1, &submit_info, VK_NULL_HANDLE);
    }
    if (result == VK_SUCCESS) {
        result = vkQueueWaitIdle(impl_->graphics_queue);
    }
    vkFreeCommandBuffers(
        impl_->device, impl_->command_pool, 1, &command_buffer);
    if (result != VK_SUCCESS) {
        impl_->error = "graphics draw failed with VkResult " +
                       std::to_string(result);
        return false;
    }
    target.rendered = true;
    impl_->error.clear();
    return true;
}

bool VulkanBackend::read_render_target(
    std::uint32_t id,
    std::span<std::byte> rgba8_data) {
    const auto target = impl_->render_targets.find(id);
    if (!available() || target == impl_->render_targets.end()) {
        impl_->error = "render target does not exist or Vulkan is unavailable";
        return false;
    }
    const auto expected_size =
        static_cast<std::uint64_t>(target->second.width) *
        target->second.height * 4U;
    if (!target->second.rendered || rgba8_data.size() != expected_size) {
        impl_->error = "render target must be drawn and read with an exact RGBA8 buffer";
        return false;
    }
    std::memcpy(
        rgba8_data.data(),
        target->second.readback.mapped,
        rgba8_data.size());
    impl_->error.clear();
    return true;
}

} // namespace pcxps5
