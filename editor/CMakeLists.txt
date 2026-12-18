# The editor is layered so engine code never links it:
#   AetherEditorCore  undo/redo commands, selection, the open scene, gizmo and picking maths. No ImGui, so it
#                     builds and is tested on every platform.
#   AetherEditorLib   the Dear ImGui user interface: ImGui backends on the engine's RHI and platform layer, and
#                     the Hierarchy, Inspector, Scene view and Console panels (Windows only, like the renderer).
#   AetherEditor      the executable.
add_library(AetherEditorCore STATIC
    core/include/aether/editor/AssetTools.h
    core/include/aether/editor/EditorCamera.h
    core/include/aether/editor/EditorMath.h
    core/include/aether/editor/Gizmo.h
    core/include/aether/editor/SceneCommands.h
    core/include/aether/editor/SceneDocument.h
    core/include/aether/editor/SceneSnapshot.h
    core/include/aether/editor/SceneViewTools.h
    core/include/aether/editor/Selection.h
    core/include/aether/editor/UndoStack.h
    core/src/AssetTools.cpp
    core/src/EditorCamera.cpp
    core/src/EditorMath.cpp
    core/src/Gizmo.cpp
    core/src/SceneCommands.cpp
    core/src/SceneDocument.cpp
    core/src/SceneSnapshot.cpp
    core/src/SceneViewTools.cpp
    core/src/Selection.cpp
    core/src/UndoStack.cpp)
add_library(Aether::EditorCore ALIAS AetherEditorCore)
target_include_directories(AetherEditorCore PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/core/include")
target_compile_features(AetherEditorCore PUBLIC cxx_std_20)
target_link_libraries(AetherEditorCore PUBLIC Aether::Scene Aether::Assets Aether::Platform)
aether_configure_target(AetherEditorCore "Editor")

if(NOT WIN32 OR NOT AETHER_BUILD_EDITOR)
    return()
endif()

find_package(imgui CONFIG REQUIRED)

aether_add_shaders(AetherEditorShaders
    SOURCES
        shaders/ImGui.hlsl)
set_target_properties(AetherEditorShaders PROPERTIES FOLDER "Editor")

add_library(AetherEditorLib STATIC
    src/AssetBrowserPanel.cpp
    src/ConsolePanel.cpp
    src/Editor.cpp
    src/Editor.h
    src/HierarchyPanel.cpp
    src/ImGuiPlatform.cpp
    src/ImGuiPlatform.h
    src/ImGuiRenderer.cpp
    src/ImGuiRenderer.h
    src/InspectorPanel.cpp
    src/Panels.h
    src/SceneViewPanel.cpp)
add_library(Aether::EditorLib ALIAS AetherEditorLib)
target_include_directories(AetherEditorLib PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(AetherEditorLib PUBLIC Aether::EditorCore Aether::Engine imgui::imgui)
aether_configure_target(AetherEditorLib "Editor")
add_dependencies(AetherEditorLib AetherEditorShaders)

aether_add_executable(AetherEditor
    FOLDER "Editor"
    SOURCES
        src/EditorApp.cpp
        src/EditorApp.h
        src/Main.cpp
    DEPS
        Aether::EditorLib)
target_compile_definitions(AetherEditor PRIVATE
    AETHER_SAMPLE_PROJECT_DIR="${PROJECT_SOURCE_DIR}/samples/SampleProject")

if(AETHER_BUILD_TESTS)
    # Smoke test: start the editor, draw 120 frames and quit. Needs a GPU, so CI skips 'smoke'.
    add_test(NAME smoke.AetherEditor COMMAND AetherEditor --reset-layout --max-frames 120)
    set_tests_properties(smoke.AetherEditor PROPERTIES LABELS "smoke" TIMEOUT 60)
endif()
