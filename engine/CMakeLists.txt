# Engine modules, lowest layer first. Each module may only depend on modules above it in this list.
add_subdirectory(core)      # Aether::Core      types, asserts, logging, math, handles, allocators
add_subdirectory(platform)  # Aether::Platform  window, events, timing, file I/O (SDL3 backend)
add_subdirectory(reflection) # Aether::Reflection type metadata, DataNode, YAML-style text, serializer
add_subdirectory(jobs)      # Aether::Jobs      the job system: worker pool and task graph
if(WIN32)
    add_subdirectory(rhi)   # Aether::Rhi       render hardware interface over Direct3D 12
    add_subdirectory(render) # Aether::Render   render graph and the 2D/3D renderer
endif()
add_subdirectory(runtime)   # Aether::Runtime   application and main loop
add_subdirectory(scene)     # Aether::Scene     game objects, transform hierarchy, components, scene files
add_subdirectory(assets)    # Aether::Assets    GUIDs, importers, the import cache and the asset database
if(WIN32)
    add_subdirectory(scenerender) # Aether::SceneRender draws scenes with the renderer
endif()
if(AETHER_BUILD_SCRIPTING)
    add_subdirectory(scripting) # Aether::Scripting  the CoreCLR host and the C# binding layer
endif()

# Umbrella target for applications built on the engine (editor, samples, the player).
add_library(AetherEngine INTERFACE)
add_library(Aether::Engine ALIAS AetherEngine)
target_link_libraries(AetherEngine INTERFACE
    Aether::Core Aether::Platform Aether::Reflection Aether::Jobs Aether::Runtime Aether::Scene Aether::Assets)
if(WIN32)
    target_link_libraries(AetherEngine INTERFACE Aether::Rhi Aether::Render Aether::SceneRender)
endif()
if(AETHER_BUILD_SCRIPTING)
    target_link_libraries(AetherEngine INTERFACE Aether::Scripting)
endif()
