#include <aether/editor/EditorCamera.h>
#include <aether/editor/EditorMath.h>
#include <aether/editor/Gizmo.h>
#include <aether/editor/SceneViewTools.h>
#include <aether/math/Math.h>

#include <doctest/doctest.h>

#include <cmath>
#include <ostream> // doctest prints std::string_view operands through operator<<

using namespace aether;
using namespace aether::editor;

namespace
{

constexpr Vec2 kViewportMin = {100.0f, 50.0f};
constexpr Vec2 kViewportSize = {800.0f, 600.0f};

SceneView MakeView(Vec3 eye, Vec3 target)
{
    const Mat4 view = Mat4::LookAt(eye, target, Vec3::Up());
    const Mat4 projection =
        Mat4::Perspective(math::ToRadians(60.0f), kViewportSize.x / kViewportSize.y, 0.1f, 100.0f);
    return SceneView(view, projection, kViewportMin, kViewportSize);
}

Vec2 ViewportCenter()
{
    return kViewportMin + kViewportSize * 0.5f;
}

std::optional<Aabb> UnitCubeBounds(const AssetRef& mesh)
{
    if (mesh.guid == builtin::kCube)
    {
        return Aabb{{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
    }
    return std::nullopt;
}

bool Near(Vec3 a, Vec3 b, f32 eps = 1e-3f)
{
    return Length(a - b) <= eps;
}

} // namespace

TEST_SUITE("Editor")
{
    TEST_CASE("Ray intersections")
    {
        const Ray ray{{0.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}};
        CHECK(IntersectRayPlane(ray, Vec3::Zero(), {0.0f, 0.0f, 1.0f}).value() == doctest::Approx(5.0f));
        CHECK_FALSE(IntersectRayPlane(ray, Vec3::Zero(), {1.0f, 0.0f, 0.0f}));        // parallel
        CHECK_FALSE(IntersectRayPlane(ray, {0.0f, 0.0f, 10.0f}, {0.0f, 0.0f, 1.0f})); // behind

        const Aabb box{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
        CHECK(IntersectRayAabb(ray, box).value() == doctest::Approx(4.0f));
        CHECK_FALSE(IntersectRayAabb(Ray{{3.0f, 0.0f, 5.0f}, {0.0f, 0.0f, -1.0f}}, box));
        CHECK(IntersectRayAabb(Ray{Vec3::Zero(), {1.0f, 0.0f, 0.0f}}, box).value() == 0.0f); // inside

        // A box scaled by 2 and moved: distances stay in world units.
        const Mat4 world = Mat4::TRS({0.0f, 0.0f, -3.0f}, Quat::Identity(), {2.0f, 2.0f, 2.0f});
        CHECK(IntersectRayOrientedBox(ray, box, world).value() == doctest::Approx(6.0f));

        // The closest point on the X axis to a ray going down through x = 2.
        const Ray down{{2.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
        CHECK(ClosestPointOnLine(Vec3::Zero(), {1.0f, 0.0f, 0.0f}, down).value() == doctest::Approx(2.0f));
        CHECK_FALSE(ClosestPointOnLine(Vec3::Zero(), {0.0f, 1.0f, 0.0f}, down));

        CHECK(DistanceToSegment({0.0f, 1.0f}, {-1.0f, 0.0f}, {1.0f, 0.0f}) == doctest::Approx(1.0f));
        CHECK(DistanceToSegment({3.0f, 0.0f}, {-1.0f, 0.0f}, {1.0f, 0.0f}) == doctest::Approx(2.0f));
    }

    TEST_CASE("The scene view projects points and casts rays through pixels")
    {
        const SceneView view = MakeView({0.0f, 0.0f, 5.0f}, Vec3::Zero());
        const std::optional<Vec2> center = view.WorldToScreen(Vec3::Zero());
        REQUIRE(center);
        CHECK(center->x == doctest::Approx(ViewportCenter().x));
        CHECK(center->y == doctest::Approx(ViewportCenter().y));
        // +Y goes up the screen (smaller y), +X to the right.
        CHECK(view.WorldToScreen({0.0f, 1.0f, 0.0f})->y < center->y);
        CHECK(view.WorldToScreen({1.0f, 0.0f, 0.0f})->x > center->x);
        CHECK_FALSE(view.WorldToScreen({0.0f, 0.0f, 10.0f})); // behind the camera

        const Ray ray = view.ScreenToRay(*view.WorldToScreen({1.0f, 0.5f, 0.0f}));
        const std::optional<f32> t = IntersectRayPlane(ray, Vec3::Zero(), {0.0f, 0.0f, 1.0f});
        REQUIRE(t);
        CHECK(Near(ray.At(*t), {1.0f, 0.5f, 0.0f}));

        // At distance 5 with a 60 degree view 600 pixels high, one unit covers 600 / (2 * 5 * tan 30) pixels.
        CHECK(view.PixelsPerUnit(Vec3::Zero()) ==
              doctest::Approx(600.0f / (10.0f * std::tan(math::ToRadians(30.0f)))));

        Vec2 a;
        Vec2 b;
        CHECK(view.ProjectSegment({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 20.0f}, a, b)); // cut at the near plane
        CHECK(a.x == doctest::Approx(center->x));
        CHECK_FALSE(view.ProjectSegment({0.0f, 0.0f, 10.0f}, {1.0f, 0.0f, 10.0f}, a, b));
    }

    TEST_CASE("The editor camera looks at its pivot and moves like the Scene view should")
    {
        EditorCamera camera;
        camera.LookAt({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        CHECK(Near(camera.GetPosition(), {0.0f, 0.0f, 10.0f}));
        CHECK(Near(camera.GetForward(), {0.0f, 0.0f, -1.0f}));
        CHECK(camera.GetDistance() == doctest::Approx(10.0f));

        camera.LookAt({5.0f, 5.0f, 5.0f}, {1.0f, 1.0f, 1.0f});
        CHECK(Near(camera.GetPosition(), {5.0f, 5.0f, 5.0f}));
        CHECK(Near(camera.GetForward(), Normalize(Vec3{-1.0f, -1.0f, -1.0f})));
        // The view matrix puts the pivot straight ahead.
        CHECK(Near(TransformPoint(camera.GetViewMatrix(), {1.0f, 1.0f, 1.0f}),
                   {0.0f, 0.0f, -camera.GetDistance()}));

        // Looking around keeps the camera where it is; orbiting keeps the pivot.
        camera.LookAt({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        camera.Look({100.0f, 0.0f});
        CHECK(Near(camera.GetPosition(), {0.0f, 0.0f, 10.0f}));
        CHECK(camera.GetForward().x > 0.0f); // mouse right turns right
        camera.LookAt({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        camera.Orbit({100.0f, 0.0f});
        CHECK(Near(camera.GetPivot(), Vec3::Zero()));
        CHECK(camera.GetDistance() == doctest::Approx(10.0f));

        // Zooming in gets closer; panning moves the pivot sideways.
        camera.LookAt({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        camera.Zoom(1.0f);
        CHECK(camera.GetDistance() < 10.0f);
        camera.Pan({50.0f, 0.0f}, 600.0f);
        CHECK(camera.GetPivot().x < 0.0f); // dragging right moves the world right, the camera left

        camera.Frame({3.0f, 0.0f, 0.0f}, 1.0f);
        CHECK(Near(camera.GetPivot(), {3.0f, 0.0f, 0.0f}));
        CHECK(camera.GetDistance() > 1.0f);

        camera.LookAt({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        camera.Fly({0.0f, 0.0f, 1.0f}, 1.0f, false);
        CHECK(camera.GetPosition().z == doctest::Approx(10.0f - camera.flySpeed));
    }

    TEST_CASE("The translate gizmo drags along an axis and snaps")
    {
        const SceneView view = MakeView({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        Gizmo gizmo;
        const Vec3 position = Vec3::Zero();
        const Quat rotation = Quat::Identity();
        const f32 worldSize = gizmo.sizePixels / view.PixelsPerUnit(position);

        // Grab the X axis halfway along.
        const Vec2 grab = *view.WorldToScreen({worldSize * 0.6f, 0.0f, 0.0f});
        CHECK(gizmo.HitTest(view, position, rotation, grab) == GizmoHandle::X);
        CHECK(gizmo.HitTest(view, position, rotation, *view.WorldToScreen(position)) == GizmoHandle::View);
        CHECK(gizmo.HitTest(view, position, rotation, grab + Vec2{0.0f, 40.0f}) == GizmoHandle::None);

        GizmoDelta delta;
        bool started = false;
        bool finished = false;
        GizmoInput input;
        input.mouse = grab;
        input.mousePressed = true;
        input.mouseDown = true;
        CHECK(gizmo.Update(view, position, rotation, input, delta, started, finished));
        CHECK(started);
        CHECK(gizmo.GetActiveHandle() == GizmoHandle::X);

        // Move the mouse 1.2 units along the axis: only X changes.
        input.mousePressed = false;
        input.mouse = *view.WorldToScreen({worldSize * 0.6f + 1.2f, 0.0f, 0.0f}) + Vec2{0.0f, 3.0f};
        CHECK(gizmo.Update(view, position, rotation, input, delta, started, finished));
        CHECK(Near(delta.translation, {1.2f, 0.0f, 0.0f}, 1e-2f));

        input.snap = true;
        CHECK(gizmo.Update(view, position, rotation, input, delta, started, finished));
        CHECK(Near(delta.translation, {1.0f, 0.0f, 0.0f}));

        input.mouseDown = false;
        CHECK_FALSE(gizmo.Update(view, position, rotation, input, delta, started, finished));
        CHECK(finished);
        CHECK(Near(delta.translation, {1.0f, 0.0f, 0.0f}));
        CHECK_FALSE(gizmo.IsActive());

        GizmoDrawList draw;
        gizmo.Draw(view, position, rotation, draw);
        CHECK_FALSE(draw.lines.empty());
        CHECK_FALSE(draw.polygons.empty());
    }

    TEST_CASE("The rotate gizmo turns about the grabbed ring")
    {
        // Look down from above, so the Y ring lies flat on the screen.
        const SceneView view = MakeView({0.0f, 10.0f, 0.001f}, Vec3::Zero());
        Gizmo gizmo;
        gizmo.mode = GizmoMode::Rotate;
        const f32 size = gizmo.sizePixels / view.PixelsPerUnit(Vec3::Zero());

        const Vec2 grab = *view.WorldToScreen({size, 0.0f, 0.0f}); // on the Y ring, at +X
        CHECK(gizmo.HitTest(view, Vec3::Zero(), Quat::Identity(), grab) == GizmoHandle::Y);

        GizmoDelta delta;
        bool started = false;
        bool finished = false;
        GizmoInput input{grab, true, true, false};
        gizmo.Update(view, Vec3::Zero(), Quat::Identity(), input, delta, started, finished);
        REQUIRE(started);
        // Drag to -Z: a quarter turn from +X to -Z is +90 degrees about +Y.
        input.mousePressed = false;
        input.mouse = *view.WorldToScreen({0.0f, 0.0f, -size});
        gizmo.Update(view, Vec3::Zero(), Quat::Identity(), input, delta, started, finished);
        CHECK(Near(delta.rotation * Vec3{1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, 1e-2f));
    }

    TEST_CASE("The scale gizmo scales along the object's own axis")
    {
        const SceneView view = MakeView({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        Gizmo gizmo;
        gizmo.mode = GizmoMode::Scale;
        const f32 size = gizmo.sizePixels / view.PixelsPerUnit(Vec3::Zero());
        const Vec2 grab = *view.WorldToScreen({0.0f, size, 0.0f});
        GizmoDelta delta;
        bool started = false;
        bool finished = false;
        GizmoInput input{grab, true, true, false};
        gizmo.Update(view, Vec3::Zero(), Quat::Identity(), input, delta, started, finished);
        REQUIRE(gizmo.GetActiveHandle() == GizmoHandle::Y);
        input.mousePressed = false;
        input.mouse = *view.WorldToScreen({0.0f, size * 2.0f, 0.0f});
        gizmo.Update(view, Vec3::Zero(), Quat::Identity(), input, delta, started, finished);
        CHECK(Near(delta.scale, {1.0f, 2.0f, 1.0f}, 1e-2f));
    }

    TEST_CASE("Gizmo drags apply in world space to every selected object, children included")
    {
        Scene scene;
        const Entity parent = scene.CreateEntity("Parent");
        scene.GetTransform(parent).position = {10.0f, 0.0f, 0.0f};
        scene.GetTransform(parent).rotation = Quat::FromAxisAngle(Vec3::Up(), math::kHalfPi);
        scene.GetTransform(parent).scale = {2.0f, 2.0f, 2.0f};
        const Entity child = scene.CreateEntity("Child", parent);
        const Entity other = scene.CreateEntity("Other");
        const Entity selected[] = {child, other};
        const std::vector<TransformStart> starts = CaptureTransformStarts(scene, selected);

        GizmoDelta move;
        move.translation = {0.0f, 0.0f, 3.0f};
        ApplyGizmoDelta(scene, starts, GizmoMode::Translate, move);
        CHECK(Near(TransformPoint(scene.ComputeWorldMatrix(child), Vec3::Zero()), {10.0f, 0.0f, 3.0f}));
        CHECK(Near(scene.GetTransform(other).position, {0.0f, 0.0f, 3.0f}));

        GizmoDelta turn;
        turn.rotation = Quat::FromAxisAngle(Vec3::Up(), math::kHalfPi);
        ApplyGizmoDelta(scene, starts, GizmoMode::Rotate, turn); // starts again from the start state
        CHECK(Near(TransformPoint(scene.ComputeWorldMatrix(child), Vec3::Zero()), {10.0f, 0.0f, 0.0f}));
        // World +X of the child now points along world -X (two quarter turns).
        Vec3 position;
        Quat worldRotation;
        DecomposeWorld(scene.ComputeWorldMatrix(child), position, worldRotation);
        CHECK(Near(worldRotation * Vec3{1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}));

        GizmoDelta scale;
        scale.scale = {1.0f, 3.0f, 1.0f};
        ApplyGizmoDelta(scene, starts, GizmoMode::Scale, scale);
        CHECK(Near(scene.GetTransform(child).scale, {1.0f, 3.0f, 1.0f}));
    }

    TEST_CASE("Clicking picks icons first, then the nearest mesh, then sprites")
    {
        RegisterSceneTypes();
        Scene scene;
        const Entity front = scene.CreateEntity("Front");
        scene.Add<MeshRenderer>(front).mesh = AssetRef(builtin::kCube);
        scene.GetTransform(front).position = {0.0f, 0.0f, 2.0f};
        const Entity back = scene.CreateEntity("Back");
        scene.Add<MeshRenderer>(back).mesh = AssetRef(builtin::kCube);
        const Entity unknownMesh = scene.CreateEntity("Unknown");
        scene.Add<MeshRenderer>(unknownMesh).mesh = AssetRef(AssetGuid{0x1234, 0x5678});
        scene.GetTransform(unknownMesh).position = {3.0f, 0.0f, 0.0f};
        const Entity light = scene.CreateEntity("Light");
        scene.Add<Light>(light);
        scene.GetTransform(light).position = {-3.0f, 0.0f, 0.0f};
        const Entity sprite = scene.CreateEntity("Sprite");
        scene.Add<SpriteRenderer>(sprite).size = {40.0f, 40.0f};
        scene.GetTransform(sprite).position = {50.0f, 50.0f, 0.0f}; // view pixels from the bottom-left
        scene.UpdateWorldTransforms();

        const SceneView view = MakeView({0.0f, 0.0f, 10.0f}, Vec3::Zero());
        CHECK(PickEntity(scene, view, ViewportCenter(), UnitCubeBounds) == front);
        CHECK(PickEntity(scene, view, *view.WorldToScreen({-3.0f, 0.0f, 0.0f}) + Vec2{5.0f, 0.0f},
                         UnitCubeBounds) == light);
        CHECK_FALSE(PickEntity(scene, view, *view.WorldToScreen({3.0f, 0.0f, 0.0f}), UnitCubeBounds));
        const Vec2 spriteScreen = {kViewportMin.x + 55.0f, kViewportMin.y + kViewportSize.y - 45.0f};
        CHECK(PickEntity(scene, view, spriteScreen, UnitCubeBounds) == sprite);

        const Entity both[] = {front, light};
        const std::optional<Aabb> bounds = ComputeWorldBounds(scene, both, UnitCubeBounds);
        REQUIRE(bounds);
        CHECK(Near(bounds->min, {-3.5f, -0.5f, -0.5f}));
        CHECK(Near(bounds->max, {0.5f, 0.5f, 2.5f}));
    }
}
