#include <aether/editor/SceneViewTools.h>

#include <cmath>

namespace aether::editor
{
namespace
{

Vec3 WorldPosition(const Mat4& world)
{
    return TransformPoint(world, Vec3::Zero());
}

// A sprite's rectangle in screen pixels: sprites use the view's pixels with the origin at the bottom-left.
bool HitSprite(const Scene& scene, const SceneView& view, Entity entity, const SpriteRenderer& sprite,
               Vec2 mouse)
{
    const Mat4& world = scene.GetWorldMatrix(entity);
    const Vec3 xAxis = TransformDirection(world, {1.0f, 0.0f, 0.0f});
    const Vec3 yAxis = TransformDirection(world, {0.0f, 1.0f, 0.0f});
    const Vec3 position = WorldPosition(world);
    const Vec2 size = sprite.size * Vec2{Length(Vec2{xAxis.x, xAxis.y}), Length(Vec2{yAxis.x, yAxis.y})};
    const f32 rotation = std::atan2(xAxis.y, xAxis.x);

    // Mouse in the sprite's pixel space (+Y up), then in the sprite's own frame.
    const Vec2 pixel = {mouse.x - view.GetViewportMin().x,
                        view.GetViewportMin().y + view.GetViewportSize().y - mouse.y};
    const Vec2 offset = pixel - Vec2{position.x, position.y};
    const f32 c = std::cos(-rotation);
    const f32 s = std::sin(-rotation);
    const Vec2 local = {offset.x * c - offset.y * s, offset.x * s + offset.y * c};
    return std::abs(local.x) <= std::abs(size.x) * 0.5f && std::abs(local.y) <= std::abs(size.y) * 0.5f;
}

} // namespace

bool HasSceneIcon(const Scene& scene, Entity entity)
{
    return scene.Has<Camera>(entity) || scene.Has<Light>(entity);
}

Entity PickEntity(const Scene& scene, const SceneView& view, Vec2 mouse, const MeshBoundsLookup& meshBounds)
{
    // Icons win: they sit on top of everything.
    Entity bestIcon;
    f32 bestIconDistance = 1e30f;
    scene.ForEachEntity(
        [&](Entity entity)
        {
            if (!HasSceneIcon(scene, entity))
            {
                return;
            }
            const Vec3 position = WorldPosition(scene.GetWorldMatrix(entity));
            const std::optional<Vec2> screen = view.WorldToScreen(position);
            if (screen && Length(*screen - mouse) <= kIconPickPixels)
            {
                const f32 distance = Length(position - view.GetCameraPosition());
                if (distance < bestIconDistance)
                {
                    bestIconDistance = distance;
                    bestIcon = entity;
                }
            }
        });
    if (bestIcon)
    {
        return bestIcon;
    }

    const Ray ray = view.ScreenToRay(mouse);
    Entity bestMesh;
    f32 bestMeshDistance = 1e30f;
    scene.Each<MeshRenderer>(
        [&](Entity entity, const MeshRenderer& mesh)
        {
            const std::optional<Aabb> bounds = meshBounds ? meshBounds(mesh.mesh) : std::nullopt;
            if (!bounds)
            {
                return;
            }
            // Flat meshes (the plane) get a little thickness so they can be clicked edge-on.
            Aabb box = *bounds;
            for (usize axis = 0; axis < 3; ++axis)
            {
                if (box.max[axis] - box.min[axis] < 0.01f)
                {
                    box.min[axis] -= 0.005f;
                    box.max[axis] += 0.005f;
                }
            }
            const std::optional<f32> t = IntersectRayOrientedBox(ray, box, scene.GetWorldMatrix(entity));
            if (t && *t < bestMeshDistance)
            {
                bestMeshDistance = *t;
                bestMesh = entity;
            }
        });
    if (bestMesh)
    {
        return bestMesh;
    }

    // Sprites: the highest layer under the mouse.
    Entity bestSprite;
    i32 bestLayer = 0;
    scene.Each<SpriteRenderer>(
        [&](Entity entity, const SpriteRenderer& sprite)
        {
            if (HitSprite(scene, view, entity, sprite, mouse) && (!bestSprite || sprite.layer >= bestLayer))
            {
                bestSprite = entity;
                bestLayer = sprite.layer;
            }
        });
    return bestSprite;
}

std::optional<Aabb> ComputeWorldBounds(const Scene& scene, std::span<const Entity> entities,
                                       const MeshBoundsLookup& meshBounds)
{
    std::optional<Aabb> result;
    const auto add = [&](Vec3 point)
    {
        if (!result)
        {
            result = Aabb{point, point};
        }
        else
        {
            result->min = Min(result->min, point);
            result->max = Max(result->max, point);
        }
    };
    for (const Entity entity : entities)
    {
        if (!scene.IsAlive(entity))
        {
            continue;
        }
        const Mat4& world = scene.GetWorldMatrix(entity);
        const MeshRenderer* mesh = scene.TryGet<MeshRenderer>(entity);
        const std::optional<Aabb> bounds = mesh && meshBounds ? meshBounds(mesh->mesh) : std::nullopt;
        if (bounds)
        {
            for (u32 corner = 0; corner < 8; ++corner)
            {
                const Vec3 local = {(corner & 1) ? bounds->max.x : bounds->min.x,
                                    (corner & 2) ? bounds->max.y : bounds->min.y,
                                    (corner & 4) ? bounds->max.z : bounds->min.z};
                add(TransformPoint(world, local));
            }
        }
        else
        {
            const Vec3 position = WorldPosition(world);
            add(position - Vec3{0.5f, 0.5f, 0.5f});
            add(position + Vec3{0.5f, 0.5f, 0.5f});
        }
    }
    return result;
}

std::vector<TransformStart> CaptureTransformStarts(const Scene& scene, std::span<const Entity> entities)
{
    std::vector<TransformStart> starts;
    for (const Entity entity : entities)
    {
        if (!scene.IsAlive(entity))
        {
            continue;
        }
        TransformStart start;
        start.entity = scene.GetId(entity);
        start.local = scene.GetTransform(entity);
        start.world = scene.ComputeWorldMatrix(entity);
        const Entity parent = scene.GetParent(entity);
        start.parentWorld = parent ? scene.ComputeWorldMatrix(parent) : Mat4::Identity();
        starts.push_back(start);
    }
    return starts;
}

void ApplyGizmoDelta(Scene& scene, std::span<const TransformStart> starts, GizmoMode mode,
                     const GizmoDelta& delta)
{
    for (const TransformStart& start : starts)
    {
        const Entity entity = scene.FindById(start.entity);
        if (!entity)
        {
            continue;
        }
        Transform& transform = scene.GetTransform(entity);
        transform = start.local;
        switch (mode)
        {
        case GizmoMode::Translate:
        {
            const Vec3 worldPosition = WorldPosition(start.world) + delta.translation;
            transform.position = TransformPoint(Inverse(start.parentWorld), worldPosition);
            break;
        }
        case GizmoMode::Rotate:
        {
            Vec3 position;
            Quat worldRotation;
            DecomposeWorld(start.world, position, worldRotation);
            Vec3 parentPosition;
            Quat parentRotation;
            DecomposeWorld(start.parentWorld, parentPosition, parentRotation);
            transform.rotation = Normalize(Inverse(parentRotation) * (delta.rotation * worldRotation));
            break;
        }
        case GizmoMode::Scale:
            transform.scale = start.local.scale * delta.scale;
            break;
        }
    }
}

} // namespace aether::editor
