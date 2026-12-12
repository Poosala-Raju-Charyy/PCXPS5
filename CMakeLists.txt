cmake_minimum_required(VERSION 3.21)

project(PCXPS5
    VERSION 0.1.1
    DESCRIPTION "Experimental PS5 compatibility-layer research"
    LANGUAGES CXX
)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(pcxps5_core
    src/command_line.cpp
    src/elf64_loader.cpp
    src/guest_gpu_commands.cpp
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
install(TARGETS pcxps5 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

option(PCXPS5_BUILD_GUI "Build the Qt Widgets launcher when Qt 6 is available" ON)
if(PCXPS5_BUILD_GUI)
    find_package(Qt6 6.2 COMPONENTS Widgets QUIET)
    if(Qt6Widgets_FOUND)
        add_executable(pcxps5_gui
            src/launcher_gui.cpp
        )
        target_link_libraries(pcxps5_gui PRIVATE pcxps5_core Qt6::Widgets)
        target_compile_definitions(pcxps5_gui PRIVATE
            PCXPS5_VERSION="${PROJECT_VERSION}"
        )
        install(TARGETS pcxps5_gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    else()
        message(STATUS "Qt 6 Widgets not found; skipping pcxps5_gui")
    endif()
endif()

if(MSVC)
    target_compile_options(pcxps5_core PRIVATE /W4 /permissive-)
    target_compile_options(pcxps5 PRIVATE /W4 /permissive-)
    if(TARGET pcxps5_gui)
        target_compile_options(pcxps5_gui PRIVATE /W4 /permissive-)
    endif()
else()
    target_compile_options(pcxps5_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(pcxps5 PRIVATE -Wall -Wextra -Wpedantic)
    if(TARGET pcxps5_gui)
        target_compile_options(pcxps5_gui PRIVATE -Wall -Wextra -Wpedantic)
    endif()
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
    target_compile_definitions(pcxps5_vulkan_tests PRIVATE
        PCXPS5_TEST_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/shaders"
    )
    add_test(NAME vulkan_backend_tests COMMAND pcxps5_vulkan_tests)

    add_executable(pcxps5_elf_tests
        tests/elf64_loader_tests.cpp
    )
    target_link_libraries(pcxps5_elf_tests PRIVATE pcxps5_core)
    add_test(NAME elf64_loader_tests COMMAND pcxps5_elf_tests)
endif()

set(CPACK_PACKAGE_NAME "pcxps5")
set(CPACK_PACKAGE_VENDOR "Poosala-Raju-Charyy")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Experimental PlayStation 5 compatibility research tools")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME
    "pcxps5-${PROJECT_VERSION}-${CMAKE_SYSTEM_PROCESSOR}")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Poosala-Raju-Charyy")
set(CPACK_DEBIAN_PACKAGE_SECTION "games")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_GENERATOR "DEB")
include(CPack)
