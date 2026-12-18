#pragma once

#include <aether/math/Mat4.h>
#include <aether/reflection/AssetRef.h>
#include <aether/reflection/TypeId.h>

// The built-in components of milestone 3. Every game object has a Transform; the others are optional. The
// remaining built-ins from the spec (Animator, Particle System, Rigidbody, Collider, Audio Source and
// Listener, Canvas) arrive with their systems in later milestones.
//
// Components are plain data. Systems (the scene renderer today, physics and animation later) read them; the
// reflection metadata registered in RegisterSceneTypes() is what saves, loads and (milestone 4) edits them.

namespace aether
{

// Position, rotation and scale relative to the parent game object (or the world for a root object).
struct Transform
{
    AE_REFLECT_TYPE(Transform);

    Vec3 position;
    Quat rotation;
    Vec3 scale = Vec3::One();

    Mat4 LocalMatrix() const { return Mat4::TRS(position, rotation, scale); }
};

enum class CameraProjection : u8
{
    Perspective,
    Orthographic,
};

// Looks down its Transform's -Z axis with +Y up. The scene renderer uses the camera with the highest
// priority.
struct Camera
{
    AE_REFLECT_TYPE(Camera);

    CameraProjection projection = CameraProjection::Perspective;
    f32 fieldOfView = 60.0f;     // vertical, in degrees (perspective)
    f32 orthographicSize = 5.0f; // half the visible height, in world units (orthographic)
    f32 nearClip = 0.1f;
    f32 farClip = 1000.0f;
    Vec3 clearColor = {0.02f, 0.025f, 0.035f}; // linear
    i32 priority = 0;
};

// Draws a mesh at the game object's Transform. The material is a material asset (imported with a model) when
// `material` is set, and the inline metallic-roughness values below otherwise.
struct MeshRenderer
{
    AE_REFLECT_TYPE(MeshRenderer);

    AssetRef mesh;
    AssetRef material;                         // none: the inline values below
    Vec4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f}; // linear
    f32 metallic = 0.0f;
    f32 roughness = 0.5f;
    AssetRef baseColorTexture; // none: white
};

// A 2D sprite. Its Transform's X and Y position place it (in pixels with the default sprite camera, origin at
// the bottom-left), its rotation about Z turns it and its X and Y scale multiply `size`.
struct SpriteRenderer
{
    AE_REFLECT_TYPE(SpriteRenderer);

    AssetRef texture; // none: white
    Vec4 color = {1.0f, 1.0f, 1.0f, 1.0f};
    Vec2 size = {64.0f, 64.0f};
    Vec4 uvRect = {0.0f, 0.0f, 1.0f, 1.0f}; // min u, min v, max u, max v
    i32 layer = 0;                          // higher layers draw on top
};

enum class LightType : u8
{
    Directional,
    Point,
    Spot,
};

// Shines along its Transform's -Z axis. The renderer currently draws one directional light; point and spot
// lights are saved and loaded already and light up in milestone 8.
struct Light
{
    AE_REFLECT_TYPE(Light);

    LightType type = LightType::Directional;
    Vec3 color = {1.0f, 1.0f, 1.0f};
    f32 intensity = 3.0f;
    f32 range = 10.0f;     // point and spot
    f32 spotAngle = 45.0f; // spot, full cone angle in degrees
};

// Scene-wide values saved with the scene.
struct SceneSettings
{
    AE_REFLECT_TYPE(SceneSettings);

    Vec3 ambientLight = {0.08f, 0.09f, 0.11f}; // linear
};

// Registers the reflection metadata of the types above and the built-in components. Called by every Scene
// constructor; safe to call more than once.
void RegisterSceneTypes();

} // namespace aether
