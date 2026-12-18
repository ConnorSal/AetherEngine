# Aether::Scene - scenes and game objects: the transform hierarchy, components in packed arrays, the
# built-in components and saving and loading scenes as text.
aether_add_module(Scene
    SOURCES
        include/aether/scene/ComponentPool.h
        include/aether/scene/ComponentRegistry.h
        include/aether/scene/Components.h
        include/aether/scene/Entity.h
        include/aether/scene/Scene.h
        include/aether/scene/SceneSerializer.h
        src/Components.cpp
        src/Scene.cpp
        src/SceneFile.cpp
        src/SceneSerializer.cpp
    PUBLIC_DEPS
        Aether::Core
        Aether::Platform
        Aether::Reflection)
