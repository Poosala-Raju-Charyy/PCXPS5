cmake_minimum_required(VERSION 3.21)

project(PCXPS5
    VERSION 0.1.0
    DESCRIPTION "Experimental PS5 compatibility-layer research"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pcxps5_core
    src/command_line.cpp
    src/elf64_loader.cpp
    src/orbis_syscall_dispatcher.cpp
    src/host_system_services.cpp
)
target_include_directories(pcxps5_core PUBLIC include)

find_package(Vulkan 1.3 QUIET)
if(Vulkan_FOUND)
    target_sources(pcxps5_core PRIVATE src/vulkan_backend.cpp)
    target_link_libraries(pcxps5_core PUBLIC Vulkan::Vulkan)
    target_compile_definitions(pcxps5_core PUBLIC PCXPS5_HAS_VULKAN=1)
else()
    target_sources(pcxps5_core PRIVATE src/vulkan_backend_stub.cpp)
    target_compile_definitions(pcxps5_core PUBLIC PCXPS5_HAS_VULKAN=0)
endif()

add_executable(pcxps5
    src/main.cpp
)
target_link_libraries(pcxps5 PRIVATE pcxps5_core)
target_compile_definitions(pcxps5 PRIVATE PCXPS5_VERSION="${PROJECT_VERSION}")

if(MSVC)
    target_compile_options(pcxps5_core PRIVATE /W4 /permissive-)
    target_compile_options(pcxps5 PRIVATE /W4 /permissive-)
else()
    target_compile_options(pcxps5_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(pcxps5 PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(pcxps5_tests
        tests/command_line_tests.cpp
    )
    target_link_libraries(pcxps5_tests PRIVATE pcxps5_core)
    add_test(NAME command_line_tests COMMAND pcxps5_tests)

    add_executable(pcxps5_syscall_tests
        tests/orbis_syscall_dispatcher_tests.cpp
    )
    target_link_libraries(pcxps5_syscall_tests PRIVATE pcxps5_core)
    add_test(NAME orbis_syscall_dispatcher_tests COMMAND pcxps5_syscall_tests)

    add_executable(pcxps5_vulkan_tests
        tests/vulkan_backend_tests.cpp
    )
    target_link_libraries(pcxps5_vulkan_tests PRIVATE pcxps5_core)
    add_test(NAME vulkan_backend_tests COMMAND pcxps5_vulkan_tests)

    add_executable(pcxps5_elf_tests
        tests/elf64_loader_tests.cpp
    )
    target_link_libraries(pcxps5_elf_tests PRIVATE pcxps5_core)
    add_test(NAME elf64_loader_tests COMMAND pcxps5_elf_tests)
endif()
