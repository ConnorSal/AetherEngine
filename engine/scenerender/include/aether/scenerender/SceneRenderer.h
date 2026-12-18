#pragma once

#include <aether/assets/AssetData.h>
#include <aether/render/Renderer.h>
#include <aether/scene/Scene.h>

#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace aether
{
namespace assets
{
class IAssetProvider;
}

// Draws a Scene with the Renderer: the Camera with the highest priority becomes the 3D camera, the first
// directional Light the sun, every MeshRenderer a mesh draw and every SpriteRenderer a sprite.
//
// Components name their meshes, materials and textures by asset GUID (AssetRef). They are resolved, in
// order, from what the application registered (RegisterBuiltinMeshes() for the built-in Cube, Sphere and
// Plane; RegisterMesh/RegisterTexture for its own), then from the asset provider (the project's
// AssetDatabase), whose artifacts are loaded on first use and loaded again whenever they are re-imported
// (hot reload). A reference that resolves to nothing is skipped with one warning per asset.
//
//   SceneRenderer sceneRenderer(renderer, &assetDatabase);
//   sceneRenderer.RegisterBuiltinMeshes();
//   ...each frame:
//   sceneRenderer.Submit(scene);
//   renderer.RenderFrame();
class SceneRenderer
{
public:
    explicit SceneRenderer(render::Renderer& renderer, const assets::IAssetProvider* assets = nullptr);
    ~SceneRenderer();
    AE_NON_COPYABLE(SceneRenderer);

    // Not owned; null: registered assets only. Changing it frees what was loaded from the previous one.
    void SetAssetProvider(const assets::IAssetProvider* assets);
    const assets::IAssetProvider* GetAssetProvider() const { return m_assets; }

    // Registered meshes and textures are owned by the caller (or the renderer, for the built-ins).
    void RegisterBuiltinMeshes();
    // `bounds` lets the editor pick the mesh with the mouse.
    void RegisterMesh(const AssetGuid& guid, render::MeshHandle mesh,
                      std::optional<render::MeshBounds> bounds = std::nullopt);
    void RegisterTexture(const AssetGuid& guid, rhi::TextureHandle texture);

    // Updates the scene's world transforms and submits this frame's camera, light and draws. With
    // `cameraOverride` (the editor's Scene view camera) the scene's own Camera components are only used for
    // the clear colour.
    void Submit(Scene& scene, const render::Camera* cameraOverride = nullptr);

    // Bounds of a mesh (loading it if needed); nullopt if it is unknown or has no bounds.
    std::optional<render::MeshBounds> FindMeshBounds(const AssetRef& asset);
    // The GPU texture of a texture asset (loading it if needed), for previews; null if unknown.
    rhi::TextureHandle FindTexture(const AssetRef& asset);

    // Frees everything loaded from the asset provider (registered assets stay).
    void ReleaseLoadedAssets();

    struct Stats
    {
        u32 meshes = 0;
        u32 sprites = 0;
        bool hasCamera = false;
        bool hasLight = false;
    };
    const Stats& GetStats() const { return m_stats; }
    // Assets loaded from the provider so far (meshes, textures, materials), counting reloads.
    u32 GetLoadCount() const { return m_loadCount; }

    // How an asset texture format is created on the GPU (Unknown: not supported).
    static rhi::Format ToRhiFormat(assets::PixelFormat format);

private:
    struct MeshEntry
    {
        render::MeshHandle mesh;
        std::optional<render::MeshBounds> bounds;
        u64 version = 0; // the provider's artifact version it was loaded from (0: the asset was missing)
        bool registered = false;
        bool owned = false;
    };
    struct TextureEntry
    {
        rhi::TextureHandle texture;
        u64 version = 0;
        bool registered = false;
        bool owned = false;
    };
    struct MaterialEntry
    {
        assets::MaterialData data;
        u64 version = 0;
        bool valid = false;
    };

    const MeshEntry* ResolveMesh(const AssetGuid& guid);
    const TextureEntry* ResolveTexture(const AssetGuid& guid);
    const MaterialEntry* ResolveMaterial(const AssetGuid& guid);
    std::optional<std::vector<u8>> LoadArtifact(const AssetGuid& guid, std::string_view kind);
    void WarnOnce(std::string_view kind, const AssetGuid& guid, std::string_view reason);

    render::Renderer& m_renderer;
    const assets::IAssetProvider* m_assets = nullptr;
    std::unordered_map<AssetGuid, MeshEntry> m_meshes;
    std::unordered_map<AssetGuid, TextureEntry> m_textures;
    std::unordered_map<AssetGuid, MaterialEntry> m_materials;
    std::unordered_set<AssetGuid> m_warned;
    Stats m_stats;
    u32 m_loadCount = 0;
};

} // namespace aether
