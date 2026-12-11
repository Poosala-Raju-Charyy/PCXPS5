#include "pcxps5/vulkan_backend.h"

#include <cstdlib>
#include <iostream>

int main() {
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

    return EXIT_SUCCESS;
}
