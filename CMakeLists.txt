# AetherEngine - root build script.
# Targets are layered: Aether::Core <- Aether::Platform <- Aether::Runtime (= Aether::Engine)
# and editor/, samples/, tests/ and scripting/ build on top of them.
cmake_minimum_required(VERSION 3.28)

project(AetherEngine
    VERSION 0.1.0
    DESCRIPTION "2D and 3D game engine with a C++20 core, an ImGui editor and C# scripting"
    LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(AetherOptions)
include(AetherCompilerOptions)
include(AetherTargets)
include(AetherFormat)

if(NOT WIN32)
    message(WARNING
        "AetherEngine v1 targets Windows x64 only. A non-Windows configure is only supported as a "
        "portability check of the platform-independent modules and may break at any time.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Put every executable and DLL in one folder per configuration so runtime DLLs (SDL3, later .NET) resolve.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

add_subdirectory(engine)

if(AETHER_BUILD_EDITOR)
    add_subdirectory(editor)
endif()

if(AETHER_BUILD_SAMPLES)
    add_subdirectory(samples)
endif()

if(AETHER_BUILD_SCRIPTING)
    add_subdirectory(scripting)
endif()

if(AETHER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
