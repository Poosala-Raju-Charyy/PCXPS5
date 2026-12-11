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
)
target_include_directories(pcxps5_core PUBLIC include)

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
    add_test(NAME pcxps5_tests COMMAND pcxps5_tests)
endif()
