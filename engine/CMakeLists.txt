# Engine modules, lowest layer first. Each module may only depend on modules above it in this list.
add_subdirectory(core)      # Aether::Core      types, asserts, logging, math
add_subdirectory(platform)  # Aether::Platform  window, events, timing, file I/O (SDL3 backend)
add_subdirectory(runtime)   # Aether::Runtime   application and main loop

# Umbrella target for applications built on the engine (editor, samples, the player).
add_library(AetherEngine INTERFACE)
add_library(Aether::Engine ALIAS AetherEngine)
target_link_libraries(AetherEngine INTERFACE Aether::Core Aether::Platform Aether::Runtime)
