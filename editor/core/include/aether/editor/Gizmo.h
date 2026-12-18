#pragma once

#include <aether/editor/EditorMath.h>

#include <vector>

// The Scene view's move, rotate and scale handles. This part is independent of the UI library: it hit-tests
// the mouse, turns drags into changes, and describes what to draw as 2D shapes in screen pixels. The editor
// draws the shapes with ImGui.

namespace aether::editor
{

enum class GizmoMode : u8
{
    Translate,
    Rotate,
    Scale,
};

enum class GizmoSpace : u8
{
    World,
    Local,
};

enum class GizmoHandle : u8
{
    None,
    X,
    Y,
    Z,
    XY,
    YZ,
    XZ,
    View, // translate: in the view plane; rotate: about the view direction; scale: uniform
};

// Colours as 0xAABBGGRR (ImGui's IM_COL32 layout).
constexpr u32 MakeColor(u8 r, u8 g, u8 b, u8 a = 255)
{
    return (static_cast<u32>(a) << 24) | (static_cast<u32>(b) << 16) | (static_cast<u32>(g) << 8) | r;
}

struct GizmoDrawList
{
    struct Line
    {
        Vec2 a;
        Vec2 b;
        u32 color = 0;
        f32 thickness = 1.0f;
    };
    struct Polygon // convex, filled
    {
        Vec2 points[4];
        u32 count = 0;
        u32 color = 0;
    };
    struct Circle
    {
        Vec2 center;
        f32 radius = 0.0f;
        u32 color = 0;
        bool filled = false;
        f32 thickness = 1.0f;
    };

    std::vector<Line> lines;
    std::vector<Polygon> polygons;
    std::vector<Circle> circles;

    void Clear()
    {
        lines.clear();
        polygons.clear();
        circles.clear();
    }
};

struct GizmoInput
{
    Vec2 mouse;
    bool mousePressed = false; // left button went down this frame
    bool mouseDown = false;
    bool snap = false; // Ctrl held: move in 0.5 unit steps, rotate in 15 degree steps, scale in 0.1 steps
};

// What a drag does, relative to the state when it started.
struct GizmoDelta
{
    Vec3 translation;                 // world units, in world space
    Quat rotation = Quat::Identity(); // world-space rotation about the gizmo's position
    Vec3 scale = Vec3::One();         // factor along the object's own axes
};

class Gizmo
{
public:
    GizmoMode mode = GizmoMode::Translate;
    GizmoSpace space = GizmoSpace::World;
    f32 sizePixels = 110.0f; // length of the axes on screen
    f32 translateSnap = 0.5f;
    f32 rotateSnapDegrees = 15.0f;
    f32 scaleSnap = 0.1f;

    // Call once a frame with the selection's world position and rotation. Returns true while a drag is
    // under way; `delta` then holds the change since the drag started. `started` and `finished` report the
    // first and last frame of a drag (on the finishing frame Update returns false and `delta` holds the final
    // value).
    bool Update(const SceneView& view, Vec3 position, Quat rotation, const GizmoInput& input,
                GizmoDelta& delta, bool& started, bool& finished);

    // Adds the shapes for the current state (hover and drag highlights included).
    void Draw(const SceneView& view, Vec3 position, Quat rotation, GizmoDrawList& out) const;

    // The handle under the mouse (None when the mouse is not on the gizmo).
    GizmoHandle HitTest(const SceneView& view, Vec3 position, Quat rotation, Vec2 mouse) const;

    bool IsActive() const { return m_active != GizmoHandle::None; }
    bool IsHovered() const { return m_hovered != GizmoHandle::None; }
    GizmoHandle GetActiveHandle() const { return m_active; }
    void Cancel() { m_active = GizmoHandle::None; }

private:
    struct Axes
    {
        Vec3 axis[3];
    };
    Axes GetAxes(Quat rotation) const;
    f32 WorldSize(const SceneView& view, Vec3 position) const;
    GizmoDelta ComputeDelta(const SceneView& view, Vec2 mouse, bool snap) const;

    GizmoHandle m_hovered = GizmoHandle::None;
    GizmoHandle m_active = GizmoHandle::None;
    GizmoDelta m_lastDelta;

    // Drag state, captured when the drag starts.
    Vec3 m_startPosition;
    Quat m_startRotation;
    Axes m_startAxes;
    f32 m_startSize = 1.0f;
    Vec2 m_startMouse;
    f32 m_startParam = 0.0f; // axis drags: where on the axis the mouse grabbed
    Vec3 m_startHit;         // plane drags: where on the plane the mouse grabbed
};

} // namespace aether::editor
