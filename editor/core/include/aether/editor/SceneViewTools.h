#pragma once

#include <aether/editor/EditorMath.h>
#include <aether/editor/Gizmo.h>
#include <aether/reflection/AssetRef.h>
#include <aether/scene/Scene.h>

#include <functional>
#include <optional>
#include <span>
#include <vector>

// Scene view operations on game objects: clicking to select, framing the selection and applying gizmo drags.

namespace aether::editor
{

// Bounds of a mesh asset in its own space, if known.
using MeshBoundsLookup = std::function<std::optional<Aabb>(const AssetRef& mesh)>;

// Objects drawn as an icon in the Scene view (cameras and lights): clicks within this many pixels pick them.
inline constexpr f32 kIconPickPixels = 12.0f;

// The object under the mouse: icons first (cameras, lights), then the nearest mesh hit, then sprites. Uses
// the scene's world matrices from the last UpdateWorldTransforms(). Null when nothing is there.
Entity PickEntity(const Scene& scene, const SceneView& view, Vec2 mouse, const MeshBoundsLookup& meshBounds);

// True for objects the Scene view draws as an icon.
bool HasSceneIcon(const Scene& scene, Entity entity);

// World-space box around the objects (meshes by their bounds, other objects as a small box at their
// position), for framing them with F.
std::optional<Aabb> ComputeWorldBounds(const Scene& scene, std::span<const Entity> entities,
                                       const MeshBoundsLookup& meshBounds);

// Where the selected objects were when a gizmo drag started.
struct TransformStart
{
    EntityId entity;
    Transform local;
    Mat4 world;
    Mat4 parentWorld;
};

std::vector<TransformStart> CaptureTransformStarts(const Scene& scene, std::span<const Entity> entities);

// Moves, turns or scales every object from its start by the gizmo's delta: moves and turns happen in world
// space (each object turns about its own position), scaling along each object's own axes.
void ApplyGizmoDelta(Scene& scene, std::span<const TransformStart> starts, GizmoMode mode,
                     const GizmoDelta& delta);

} // namespace aether::editor
