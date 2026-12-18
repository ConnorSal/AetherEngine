find_package(doctest CONFIG REQUIRED)
include(doctest) # doctest_discover_tests, shipped with doctest's CMake package

set(AETHER_TEST_SOURCES
    TestMain.cpp
    core/AssertTests.cpp
    core/HandleTests.cpp
    core/LogTests.cpp
    core/MathTests.cpp
    editor/SceneCommandTests.cpp
    editor/SceneViewToolsTests.cpp
    editor/UndoStackTests.cpp
    platform/ClockTests.cpp
    platform/EventTests.cpp
    platform/FileSystemTests.cpp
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

# One CTest entry per test case, so 'ctest -R Mat4' and IDE test explorers work. Each entry is labelled with
# its suite; the 'gpu' suite renders on the WARP software rasterizer, so it needs no graphics card.
doctest_discover_tests(AetherTests ADD_LABELS 1)
