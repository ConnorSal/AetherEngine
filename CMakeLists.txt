# AetherEngine - root build script.
# Targets are layered: Aether::Core <- Aether::Platform <- Aether::Rhi <- Aether::Render, plus Aether::Runtime
# (all bundled as Aether::Engine)
# and editor/, samples/, tests/ and scripting/ build on top of them.
cmake_minimum_required(VERSION 3.28)

project(AetherEngine
    VERSION 0.1.0
    DESCRIPTION "2D and 3D game engine with a C++20 core, an ImGui editor and C# scripting"
    LANGUAGES C CXX) # C: ufbx (FBX import) is a C library

if(WIN32 AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR
        "AetherEngine builds for x64 only, but CMake picked a 32-bit compiler:\n  ${CMAKE_CXX_COMPILER}\n"
        "The Developer PowerShell starts in x86 mode by default. Open an x64 one instead, for example:\n"
        "  & \"$ENV{VSINSTALLDIR}Common7\\Tools\\Launch-VsDevShell.ps1\" -Arch amd64 -HostArch amd64\n"
        "or use the 'x64 Native Tools Command Prompt'. Then delete the build folder and configure again.")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(AetherOptions)
include(AetherCompilerOptions)
include(AetherTargets)
include(AetherFormat)
include(AetherShaders)
if(AETHER_BUILD_SCRIPTING)
    include(AetherDotNet)
else()
    # A build folder configured before milestone 5 keeps the old default (OFF) in its cache.
    message(STATUS "C# scripting is OFF (AETHER_BUILD_SCRIPTING). To turn it on, configure with "
        "-DAETHER_BUILD_SCRIPTING=ON or delete the build folder and configure again.")
endif()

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

# The C# engine API first: the native script host and every program that runs scripts depend on it.
if(AETHER_BUILD_SCRIPTING)
    add_subdirectory(scripting)
endif()

add_subdirectory(engine)

# The tests need the editor's core library even when the editor executable is switched off.
if(AETHER_BUILD_EDITOR OR AETHER_BUILD_TESTS)
    add_subdirectory(editor)
endif()

if(AETHER_BUILD_SAMPLES)
    add_subdirectory(samples)
endif()

if(AETHER_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
