# AetherEditor. Milestone 1 is an empty shell window; Dear ImGui panels arrive in milestone 4.
aether_add_executable(AetherEditor
    FOLDER "Editor"
    SOURCES
        src/EditorApp.cpp
        src/EditorApp.h
        src/Main.cpp
    DEPS
        Aether::Engine)
