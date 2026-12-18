#include <aether/core/Log.h>
#include <aether/math/Math.h>
#include <aether/scenerender/SceneRenderer.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace aether
{
namespace
{
constexpr std::string_view kLog = "SceneRenderer";
} // namespace

SceneRenderer::SceneRenderer(render::Renderer& renderer)
    : m_renderer(renderer)
{
}

void SceneRenderer::RegisterBuiltinMeshes()
{
    const auto add = [this](std::string_view id, const render::MeshData& data)
    { RegisterMesh(id, m_renderer.CreateMesh(data, id), render::ComputeBounds(data)); };
    add("builtin/Cube", render::MakeCube(1.0f));
    add("builtin/Sphere", render::MakeSphere(0.5f, 48, 24));
    add("builtin/Plane", render::MakePlane(1.0f));
}

void SceneRenderer::RegisterMesh(std::string_view assetId, render::MeshHandle mesh,
                                 std::optional<render::MeshBounds> bounds)
{
    m_meshes[std::string(assetId)] = {mesh, bounds};
}

std::optional<render::MeshBounds> SceneRenderer::FindMeshBounds(const AssetRef& asset) const
{
    const auto it = m_meshes.find(std::string_view(asset.id));
    return it != m_meshes.end() ? it->second.bounds : std::nullopt;
}

std::vector<std::string> SceneRenderer::GetMeshIds() const
{
    std::vector<std::string> ids;
    ids.reserve(m_meshes.size());
    for (const auto& [id, entry] : m_meshes)
    {
        ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

void SceneRenderer::RegisterTexture(std::string_view assetId, rhi::TextureHandle texture)
{
    m_textures[std::string(assetId)] = texture;
}

void SceneRenderer::WarnOnce(std::string_view kind, const AssetRef& asset)
{
    if (m_warned.insert(std::format("{}:{}", kind, asset.id)).second)
    {
        AE_LOG_WARN(kLog, "No {} is registered as '{}'; objects using it are skipped", kind, asset.id);
    }
}

render::MeshHandle SceneRenderer::FindMesh(const AssetRef& asset)
{
    const auto it = m_meshes.find(std::string_view(asset.id));
    if (it == m_meshes.end())
    {
        if (asset.IsSet())
        {
            WarnOnce("mesh", asset);
        }
        return {};
    }
    return it->second.mesh;
}

rhi::TextureHandle SceneRenderer::FindTexture(const AssetRef& asset)
{
    if (!asset.IsSet())
    {
        return {};
    }
    const auto it = m_textures.find(std::string_view(asset.id));
    if (it == m_textures.end())
    {
        WarnOnce("texture", asset);
        return {};
    }
    return it->second;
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
            const render::MeshHandle mesh = FindMesh(meshRenderer.mesh);
            if (!mesh)
            {
                return;
            }
            render::Material material;
            material.baseColor = meshRenderer.baseColor;
            material.metallic = meshRenderer.metallic;
            material.roughness = meshRenderer.roughness;
            material.baseColorTexture = FindTexture(meshRenderer.baseColorTexture);
            m_renderer.DrawMesh(mesh, scene.GetWorldMatrix(entity), material);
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
