#include <aether/assets/AssetDatabase.h>
#include <aether/core/Log.h>
#include <aether/math/Math.h>
#include <aether/scenerender/SceneRenderer.h>

#include <algorithm>
#include <cmath>

namespace aether
{
namespace
{
constexpr std::string_view kLog = "SceneRenderer";
} // namespace

SceneRenderer::SceneRenderer(render::Renderer& renderer, const assets::IAssetProvider* assetProvider)
    : m_renderer(renderer)
    , m_assets(assetProvider)
{
}

SceneRenderer::~SceneRenderer()
{
    ReleaseLoadedAssets();
}

void SceneRenderer::SetAssetProvider(const assets::IAssetProvider* assetProvider)
{
    if (assetProvider != m_assets)
    {
        ReleaseLoadedAssets();
        m_assets = assetProvider;
    }
}

void SceneRenderer::ReleaseLoadedAssets()
{
    if (!m_renderer.IsInitialized())
    {
        m_meshes.clear();
        m_textures.clear();
        m_materials.clear();
        return;
    }
    std::erase_if(m_meshes,
                  [this](const auto& item)
                  {
                      if (item.second.owned)
                      {
                          m_renderer.DestroyMesh(item.second.mesh);
                      }
                      return !item.second.registered;
                  });
    std::erase_if(m_textures,
                  [this](const auto& item)
                  {
                      if (item.second.owned)
                      {
                          m_renderer.DestroyTexture(item.second.texture);
                      }
                      return !item.second.registered;
                  });
    m_materials.clear();
    m_warned.clear();
}

void SceneRenderer::RegisterBuiltinMeshes()
{
    const auto add = [this](const AssetGuid& guid, const render::MeshData& data)
    {
        const std::string name(builtin::GetName(guid));
        RegisterMesh(guid, m_renderer.CreateMesh(data, name), render::ComputeBounds(data));
    };
    add(builtin::kCube, render::MakeCube(1.0f));
    add(builtin::kSphere, render::MakeSphere(0.5f, 48, 24));
    add(builtin::kPlane, render::MakePlane(1.0f));
}

void SceneRenderer::RegisterMesh(const AssetGuid& guid, render::MeshHandle mesh,
                                 std::optional<render::MeshBounds> bounds)
{
    m_meshes[guid] = {mesh, bounds, 0, true, false};
}

void SceneRenderer::RegisterTexture(const AssetGuid& guid, rhi::TextureHandle texture)
{
    m_textures[guid] = {texture, 0, true, false};
}

std::optional<render::MeshBounds> SceneRenderer::FindMeshBounds(const AssetRef& asset)
{
    const MeshEntry* entry = asset.IsSet() ? ResolveMesh(asset.guid) : nullptr;
    return entry ? entry->bounds : std::nullopt;
}

rhi::TextureHandle SceneRenderer::FindTexture(const AssetRef& asset)
{
    const TextureEntry* entry = asset.IsSet() ? ResolveTexture(asset.guid) : nullptr;
    return entry ? entry->texture : rhi::TextureHandle{};
}

void SceneRenderer::WarnOnce(std::string_view kind, const AssetGuid& guid, std::string_view reason)
{
    if (m_warned.insert(guid).second)
    {
        AE_LOG_WARN(kLog, "Cannot draw {} {}: {}; objects using it are skipped", kind, guid.ToString(),
                    reason);
    }
}

std::optional<std::vector<u8>> SceneRenderer::LoadArtifact(const AssetGuid& guid, std::string_view kind)
{
    if (!m_assets)
    {
        WarnOnce(kind, guid, "it is not registered and there is no asset database");
        return std::nullopt;
    }
    std::optional<std::vector<u8>> data = m_assets->LoadArtifact(guid);
    if (!data)
    {
        WarnOnce(kind, guid, "the asset is missing or not imported");
    }
    return data;
}

rhi::Format SceneRenderer::ToRhiFormat(assets::PixelFormat format)
{
    using assets::PixelFormat;
    switch (format)
    {
    case PixelFormat::RGBA8:
        return rhi::Format::R8G8B8A8_UNORM;
    case PixelFormat::RGBA8_SRGB:
        return rhi::Format::R8G8B8A8_SRGB;
    case PixelFormat::RGBA16F:
        return rhi::Format::R16G16B16A16_FLOAT;
    case PixelFormat::R8:
        return rhi::Format::R8_UNORM;
    case PixelFormat::BC1:
        return rhi::Format::BC1_UNORM;
    case PixelFormat::BC1_SRGB:
        return rhi::Format::BC1_SRGB;
    case PixelFormat::BC3:
        return rhi::Format::BC3_UNORM;
    case PixelFormat::BC3_SRGB:
        return rhi::Format::BC3_SRGB;
    case PixelFormat::BC4:
        return rhi::Format::BC4_UNORM;
    case PixelFormat::BC5:
        return rhi::Format::BC5_UNORM;
    case PixelFormat::BC6H_UF16:
        return rhi::Format::BC6H_UF16;
    case PixelFormat::BC7:
        return rhi::Format::BC7_UNORM;
    case PixelFormat::BC7_SRGB:
        return rhi::Format::BC7_SRGB;
    case PixelFormat::Unknown:
        break;
    }
    return rhi::Format::Unknown;
}

const SceneRenderer::MeshEntry* SceneRenderer::ResolveMesh(const AssetGuid& guid)
{
    auto it = m_meshes.find(guid);
    if (it != m_meshes.end() && it->second.registered)
    {
        return &it->second;
    }
    const u64 version = m_assets ? m_assets->GetArtifactVersion(guid) : 0;
    if (it != m_meshes.end() && it->second.version == version)
    {
        return it->second.mesh ? &it->second : nullptr;
    }
    // New, or re-imported since it was loaded: (re)load.
    MeshEntry entry;
    entry.version = version;
    if (std::optional<std::vector<u8>> data = LoadArtifact(guid, "mesh"))
    {
        if (std::optional<assets::MeshData> mesh = assets::DecodeMesh(*data))
        {
            static_assert(sizeof(assets::MeshVertex) == sizeof(render::MeshVertex));
            const std::span vertices(reinterpret_cast<const render::MeshVertex*>(mesh->vertices.data()),
                                     mesh->vertices.size());
            entry.mesh = m_renderer.CreateMesh(vertices, mesh->indices, guid.ToString());
            entry.bounds = render::MeshBounds{mesh->boundsMin, mesh->boundsMax};
            entry.owned = static_cast<bool>(entry.mesh);
            ++m_loadCount;
        }
        else
        {
            WarnOnce("mesh", guid, "the asset is not a mesh");
        }
    }
    if (it != m_meshes.end())
    {
        if (it->second.owned)
        {
            m_renderer.DestroyMesh(it->second.mesh);
        }
        it->second = entry;
    }
    else
    {
        it = m_meshes.emplace(guid, entry).first;
    }
    if (entry.mesh)
    {
        m_warned.erase(guid);
    }
    return it->second.mesh ? &it->second : nullptr;
}

const SceneRenderer::TextureEntry* SceneRenderer::ResolveTexture(const AssetGuid& guid)
{
    auto it = m_textures.find(guid);
    if (it != m_textures.end() && it->second.registered)
    {
        return &it->second;
    }
    const u64 version = m_assets ? m_assets->GetArtifactVersion(guid) : 0;
    if (it != m_textures.end() && it->second.version == version)
    {
        return it->second.texture ? &it->second : nullptr;
    }
    TextureEntry entry;
    entry.version = version;
    if (std::optional<std::vector<u8>> data = LoadArtifact(guid, "texture"))
    {
        std::optional<assets::TextureData> texture = assets::DecodeTexture(*data);
        const rhi::Format format = texture ? ToRhiFormat(texture->format) : rhi::Format::Unknown;
        if (texture && format != rhi::Format::Unknown && !texture->mips.empty())
        {
            rhi::TextureDesc desc;
            desc.width = texture->width;
            desc.height = texture->height;
            desc.mipLevels = static_cast<u16>(texture->mips.size());
            desc.format = format;
            desc.usage = rhi::TextureUsage::ShaderResource;
            const std::string name = guid.ToString();
            desc.debugName = name;
            std::vector<rhi::TextureSubresourceData> mips;
            for (usize level = 0; level < texture->mips.size(); ++level)
            {
                mips.push_back({texture->MipData(level).data(), texture->mips[level].rowPitch});
            }
            entry.texture = m_renderer.CreateTexture(desc, mips);
            entry.owned = static_cast<bool>(entry.texture);
            ++m_loadCount;
        }
        else
        {
            WarnOnce("texture", guid, "the asset is not a texture");
        }
    }
    if (it != m_textures.end())
    {
        if (it->second.owned)
        {
            m_renderer.DestroyTexture(it->second.texture);
        }
        it->second = entry;
    }
    else
    {
        it = m_textures.emplace(guid, entry).first;
    }
    if (entry.texture)
    {
        m_warned.erase(guid);
    }
    return it->second.texture ? &it->second : nullptr;
}

const SceneRenderer::MaterialEntry* SceneRenderer::ResolveMaterial(const AssetGuid& guid)
{
    const u64 version = m_assets ? m_assets->GetArtifactVersion(guid) : 0;
    auto it = m_materials.find(guid);
    if (it != m_materials.end() && it->second.version == version)
    {
        return it->second.valid ? &it->second : nullptr;
    }
    MaterialEntry entry;
    entry.version = version;
    if (std::optional<std::vector<u8>> data = LoadArtifact(guid, "material"))
    {
        if (std::optional<assets::MaterialData> material = assets::DecodeMaterial(*data))
        {
            entry.data = *material;
            entry.valid = true;
            ++m_loadCount;
            m_warned.erase(guid);
        }
        else
        {
            WarnOnce("material", guid, "the asset is not a material");
        }
    }
    it = m_materials.insert_or_assign(guid, entry).first;
    return it->second.valid ? &it->second : nullptr;
}

void SceneRenderer::Submit(Scene& scene, const render::Camera* cameraOverride)
{
    m_stats = {};
    scene.UpdateWorldTransforms();
    m_renderer.SetAmbient(scene.GetSettings().ambientLight);

    // Camera: the highest priority wins; ties go to the first in pool order.
    Entity cameraEntity;
    const Camera* camera = nullptr;
    scene.Each<Camera>(
        [&](Entity entity, Camera& candidate)
        {
            if (!camera || candidate.priority > camera->priority)
            {
                camera = &candidate;
                cameraEntity = entity;
            }
        });
    if (camera)
    {
        Vec3 position;
        Quat rotation;
        Vec3 scale;
        Decompose(scene.GetWorldMatrix(cameraEntity), position, rotation, scale);
        const f32 aspect = static_cast<f32>(m_renderer.GetViewWidth()) /
                           static_cast<f32>(std::max(m_renderer.GetViewHeight(), 1u));
        render::Camera view;
        view.view = Inverse(Mat4::TRS(position, rotation, Vec3::One())); // scale never distorts the view
        view.position = position;
        if (camera->projection == CameraProjection::Perspective)
        {
            view.projection = Mat4::Perspective(math::ToRadians(camera->fieldOfView), aspect,
                                                camera->nearClip, camera->farClip);
        }
        else
        {
            const f32 halfHeight = camera->orthographicSize;
            const f32 halfWidth = halfHeight * aspect;
            view.projection = Mat4::Orthographic(-halfWidth, halfWidth, -halfHeight, halfHeight,
                                                 camera->nearClip, camera->farClip);
        }
        m_renderer.SetCamera(view);
        m_renderer.SetClearColor(camera->clearColor);
        m_stats.hasCamera = true;
    }
    if (cameraOverride)
    {
        m_renderer.SetCamera(*cameraOverride);
    }

    // The sun: the first directional light, shining along its -Z axis.
    scene.Each<Light>(
        [&](Entity entity, Light& light)
        {
            if (m_stats.hasLight || light.type != LightType::Directional)
            {
                return;
            }
            render::DirectionalLight sun;
            const Vec3 forward = TransformDirection(scene.GetWorldMatrix(entity), {0.0f, 0.0f, -1.0f});
            sun.direction = Length(forward) > 1e-6f ? Normalize(forward) : Vec3{0.0f, -1.0f, 0.0f};
            sun.color = light.color;
            sun.intensity = light.intensity;
            m_renderer.SetLight(sun);
            m_stats.hasLight = true;
        });
    if (!m_stats.hasLight)
    {
        render::DirectionalLight off;
        off.intensity = 0.0f; // no light in the scene: ambient only
        m_renderer.SetLight(off);
    }

    scene.Each<MeshRenderer>(
        [&](Entity entity, MeshRenderer& meshRenderer)
        {
            const MeshEntry* mesh = meshRenderer.mesh.IsSet() ? ResolveMesh(meshRenderer.mesh.guid) : nullptr;
            if (!mesh)
            {
                return;
            }
            // Without a material asset the MeshRenderer's own values are the material. With one, the
            // material supplies metallic, roughness and the texture, and the base colour tints it.
            render::Material material;
            material.baseColor = meshRenderer.baseColor;
            material.metallic = meshRenderer.metallic;
            material.roughness = meshRenderer.roughness;
            AssetRef texture = meshRenderer.baseColorTexture;
            if (const MaterialEntry* asset =
                    meshRenderer.material.IsSet() ? ResolveMaterial(meshRenderer.material.guid) : nullptr)
            {
                material.baseColor = asset->data.baseColor * meshRenderer.baseColor;
                material.metallic = asset->data.metallic;
                material.roughness = asset->data.roughness;
                if (!texture.IsSet())
                {
                    texture = AssetRef(asset->data.baseColorTexture);
                }
            }
            material.baseColorTexture = FindTexture(texture);
            m_renderer.DrawMesh(mesh->mesh, scene.GetWorldMatrix(entity), material);
            ++m_stats.meshes;
        });

    scene.Each<SpriteRenderer>(
        [&](Entity entity, SpriteRenderer& spriteRenderer)
        {
            const Mat4& world = scene.GetWorldMatrix(entity);
            const Vec3 xAxis = TransformDirection(world, {1.0f, 0.0f, 0.0f});
            const Vec3 yAxis = TransformDirection(world, {0.0f, 1.0f, 0.0f});
            const Vec3 position = TransformPoint(world, Vec3::Zero());
            render::Sprite sprite;
            sprite.position = {position.x, position.y};
            sprite.size =
                spriteRenderer.size * Vec2{Length(Vec2{xAxis.x, xAxis.y}), Length(Vec2{yAxis.x, yAxis.y})};
            sprite.rotation = std::atan2(xAxis.y, xAxis.x);
            sprite.color = spriteRenderer.color;
            sprite.uvRect = spriteRenderer.uvRect;
            sprite.texture = FindTexture(spriteRenderer.texture);
            sprite.layer = spriteRenderer.layer;
            m_renderer.DrawSprite(sprite);
            ++m_stats.sprites;
        });
}

} // namespace aether
