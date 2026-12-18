#pragma once

#include <aether/render/Renderer.h>
#include <aether/scene/Scene.h>

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace aether
{

// Draws a Scene with the Renderer: the Camera with the highest priority becomes the 3D camera, the first
// directional Light the sun, every MeshRenderer a mesh draw and every SpriteRenderer a sprite.
//
// Components name their meshes and textures with AssetRef IDs. Until the asset system arrives (milestone 6)
// the application registers what each ID means: RegisterBuiltinMeshes() provides "builtin/Cube",
// "builtin/Sphere" and "builtin/Plane", and RegisterMesh/RegisterTexture add the rest. A reference to an
// unregistered ID is skipped with one warning per ID.
//
//   SceneRenderer sceneRenderer(renderer);
//   sceneRenderer.RegisterBuiltinMeshes();
//   ...each frame:
//   sceneRenderer.Submit(scene);
//   renderer.RenderFrame();
class SceneRenderer
{
public:
    explicit SceneRenderer(render::Renderer& renderer);
    AE_NON_COPYABLE(SceneRenderer);

    // The meshes are owned by the renderer and freed when it shuts down.
    void RegisterBuiltinMeshes();
    // `bounds` lets the editor pick the mesh with the mouse.
    void RegisterMesh(std::string_view assetId, render::MeshHandle mesh,
                      std::optional<render::MeshBounds> bounds = std::nullopt);
    void RegisterTexture(std::string_view assetId, rhi::TextureHandle texture);

    // Updates the scene's world transforms and submits this frame's camera, light and draws. With
    // `cameraOverride` (the editor's Scene view camera) the scene's own Camera components are only used for
    // the clear colour.
    void Submit(Scene& scene, const render::Camera* cameraOverride = nullptr);

    // Bounds of a registered mesh, if they were given when it was registered.
    std::optional<render::MeshBounds> FindMeshBounds(const AssetRef& asset) const;
    // Every registered mesh ID, sorted (the Inspector offers them).
    std::vector<std::string> GetMeshIds() const;

    struct Stats
    {
        u32 meshes = 0;
        u32 sprites = 0;
        bool hasCamera = false;
        bool hasLight = false;
    };
    const Stats& GetStats() const { return m_stats; }

private:
    struct StringHash
    {
        using is_transparent = void;
        size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
    };
    template<typename T>
    using AssetMap = std::unordered_map<std::string, T, StringHash, std::equal_to<>>;

    render::MeshHandle FindMesh(const AssetRef& asset);
    rhi::TextureHandle FindTexture(const AssetRef& asset); // null for "none" and unknown IDs
    void WarnOnce(std::string_view kind, const AssetRef& asset);

    render::Renderer& m_renderer;
    struct MeshEntry
    {
        render::MeshHandle mesh;
        std::optional<render::MeshBounds> bounds;
    };

    AssetMap<MeshEntry> m_meshes;
    AssetMap<rhi::TextureHandle> m_textures;
    std::unordered_set<std::string> m_warned;
    Stats m_stats;
};

} // namespace aether
