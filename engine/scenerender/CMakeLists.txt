# Aether::SceneRender - draws a Scene's Camera, Light, MeshRenderer and SpriteRenderer components with the
# Renderer. Sits above both Aether::Scene and Aether::Render, so neither depends on the other.
aether_add_module(SceneRender
    SOURCES
        include/aether/scenerender/SceneRenderer.h
        src/SceneRenderer.cpp
    PUBLIC_DEPS
        Aether::Render
        Aether::Scene
        Aether::Assets)
