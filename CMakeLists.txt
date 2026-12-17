# Network Utility Manager - top-level build file.
#
# Layout:
#   src/    -> the application (a static library "netman_core" + the "netman" executable)
#   tests/  -> QtTest unit tests that link the same library
#
# Configure with a preset (see CMakePresets.json), e.g.:
#   cmake --preset mingw-debug
#   cmake --build --preset mingw-debug
#   ctest --preset mingw-debug

cmake_minimum_required(VERSION 3.25)

project(NetworkUtilityManager
    VERSION 1.0.0
    DESCRIPTION "Qt 6 front end for Unix networking tools running in Ubuntu WSL"
    LANGUAGES CXX)

if(WIN32)
    enable_language(RC) # for the program icon
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.10 REQUIRED COMPONENTS Core Gui Widgets Svg Test)

# Enables AUTOMOC / AUTOUIC / AUTORCC and sensible Qt defaults.
qt_standard_project_setup()

# Strict warnings for our own code: a warning is often a bug in disguise.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
    # Optimised for debugging. Without any optimisation every file keeps its own
    # copies of thousands of small Qt functions, and linking them took half a minute.
    add_compile_options($<$<CONFIG:Debug>:-Og>)
endif()

add_subdirectory(src)

enable_testing()
add_subdirectory(tests)
