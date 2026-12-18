find_package(doctest CONFIG REQUIRED)
include(doctest) # doctest_discover_tests, shipped with doctest's CMake package

set(AETHER_TEST_SOURCES
    TestMain.cpp
    assets/AssetDataTests.cpp
    assets/AssetDatabaseTests.cpp
    assets/AssetTestUtils.h
    assets/ImporterTests.cpp
    core/AssertTests.cpp
    core/HandleTests.cpp
    core/LogTests.cpp
    core/MathTests.cpp
    editor/AssetToolsTests.cpp
    editor/SceneCommandTests.cpp
    editor/SceneViewToolsTests.cpp
    editor/UndoStackTests.cpp
    jobs/JobSystemTests.cpp
    platform/ClockTests.cpp
    platform/EventTests.cpp
    platform/FileSystemTests.cpp
    reflection/DynamicTypeTests.cpp
    reflection/TypeRegistryTests.cpp
    reflection/YamlTests.cpp
    runtime/CommandLineTests.cpp
    scene/SceneSerializerTests.cpp
    scene/SceneTests.cpp)
if(WIN32)
    list(APPEND AETHER_TEST_SOURCES
        gpu/RendererGpuTests.cpp
        gpu/SceneRendererGpuTests.cpp
        render/FakeDevice.h
        render/MeshTests.cpp
        render/RenderGraphTests.cpp
        rhi/RhiTypesTests.cpp
        runtime/RendererCommandLineTests.cpp)
endif()

# The editor's ImGui user interface (Windows only, like the renderer it draws with).
if(TARGET AetherEditorLib)
    list(APPEND AETHER_TEST_SOURCES
        editor/EditorUiTests.cpp
        gpu/EditorGpuTests.cpp)
endif()

# C# scripting: the tests host the real .NET runtime and load two versions of a test script assembly
# (bin/TestScripts/v1 and v2) to check hot reload.
if(TARGET AetherScripting)
    list(APPEND AETHER_TEST_SOURCES scripting/ScriptEngineTests.cpp)
endif()

aether_add_executable(AetherTests
    FOLDER "Tests"
    SOURCES ${AETHER_TEST_SOURCES}
    DEPS
        Aether::Engine
        Aether::EditorCore
        doctest::doctest)
if(TARGET AetherEditorLib)
    target_link_libraries(AetherTests PRIVATE Aether::EditorLib)
endif()
# Source files the asset tests import (tests/data) and the sample project (its font).
target_compile_definitions(AetherTests PRIVATE
    AETHER_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    AETHER_SAMPLE_PROJECT_DIR="${PROJECT_SOURCE_DIR}/samples/SampleProject")

if(TARGET AetherScripting)
    # One after the other: concurrent 'dotnet build' runs can trip over each other's restore.
    set(previous AetherScriptingApi)
    foreach(version v1 v2)
        aether_add_dotnet_build(AetherTestScripts_${version}
            PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/scripting/TestScripts/${version}/TestScripts.csproj"
            PROPERTIES "AetherScriptsOutput=${CMAKE_BINARY_DIR}/bin/TestScripts/${version}/"
            DEPENDS ${previous})
        add_dependencies(AetherTests AetherTestScripts_${version})
        set(previous AetherTestScripts_${version})
    endforeach()
endif()

# One CTest entry per test case, so 'ctest -R Mat4' and IDE test explorers work. Each entry is labelled with
# its suite; the 'gpu' suite renders on the WARP software rasterizer, so it needs no graphics card.
doctest_discover_tests(AetherTests ADD_LABELS 1)
