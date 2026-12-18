# Aether::Render - the render graph and the renderer (one pipeline for 2D and 3D) on top of Aether::Rhi.
aether_add_module(Render
    SOURCES
        include/aether/render/Mesh.h
        include/aether/render/RenderGraph.h
        include/aether/render/Renderer.h
        src/Mesh.cpp
        src/RenderGraph.cpp
        src/Renderer.cpp
    PUBLIC_DEPS
        Aether::Core
        Aether::Platform
        Aether::Rhi)

# HLSL compiled at build time with dxc into <exe folder>/shaders/<Name>.<vs|ps>.cso.
aether_add_shaders(AetherShaders
    SOURCES
        shaders/Mesh.hlsl
        shaders/Sprite.hlsl
        shaders/Tonemap.hlsl
    INCLUDES
        shaders/Common.hlsli)
add_dependencies(AetherRender AetherShaders)
