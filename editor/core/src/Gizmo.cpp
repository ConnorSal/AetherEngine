#include <aether/editor/Gizmo.h>
#include <aether/math/Common.h>

#include <algorithm>
#include <cmath>

namespace aether::editor
{
namespace
{

constexpr f32 kHitPixels = 7.0f;
constexpr f32 kPlaneOffset = 0.15f; // plane handles, as fractions of the gizmo size
constexpr f32 kPlaneSize = 0.25f;
constexpr f32 kViewRingScale = 1.15f;
constexpr u32 kRingSegments = 64;

constexpr u32 kAxisColors[3] = {MakeColor(232, 64, 64), MakeColor(110, 204, 60), MakeColor(66, 124, 240)};
constexpr u32 kViewColor = MakeColor(225, 225, 225);
constexpr u32 kHighlight = MakeColor(255, 214, 51);

constexpr GizmoHandle kAxisHandles[3] = {GizmoHandle::X, GizmoHandle::Y, GizmoHandle::Z};
// Planes and the two axes spanning each.
constexpr GizmoHandle kPlaneHandles[3] = {GizmoHandle::YZ, GizmoHandle::XZ, GizmoHandle::XY};
constexpr int kPlaneAxes[3][2] = {{1, 2}, {0, 2}, {0, 1}};

u32 WithAlpha(u32 color, u8 alpha)
{
    return (color & 0x00FFFFFFu) | (static_cast<u32>(alpha) << 24);
}

int AxisIndex(GizmoHandle handle)
{
    switch (handle)
    {
    case GizmoHandle::X:
        return 0;
    case GizmoHandle::Y:
        return 1;
    case GizmoHandle::Z:
        return 2;
    default:
        return -1;
    }
}

int PlaneIndex(GizmoHandle handle)
{
    switch (handle)
    {
    case GizmoHandle::YZ:
        return 0;
    case GizmoHandle::XZ:
        return 1;
    case GizmoHandle::XY:
        return 2;
    default:
        return -1;
    }
}

f32 Snap(f32 value, f32 step)
{
    return step > 0.0f ? std::round(value / step) * step : value;
}

bool PointInConvex(Vec2 p, const Vec2* points, u32 count)
{
    f32 sign = 0.0f;
    for (u32 i = 0; i < count; ++i)
    {
        const Vec2 a = points[i];
        const Vec2 b = points[(i + 1) % count];
        const f32 cross = Cross(b - a, p - a);
        if (std::abs(cross) < 1e-6f)
        {
            continue;
        }
        if (sign == 0.0f)
        {
            sign = cross;
        }
        else if ((cross > 0.0f) != (sign > 0.0f))
        {
            return false;
        }
    }
    return sign != 0.0f;
}

// Screen corners of a plane handle. False if any corner is behind the camera.
bool PlaneQuad(const SceneView& view, Vec3 position, Vec3 a, Vec3 b, f32 size, Vec2 (&out)[4])
{
    const f32 o = kPlaneOffset * size;
    const f32 e = (kPlaneOffset + kPlaneSize) * size;
    const Vec3 corners[4] = {position + a * o + b * o, position + a * e + b * o, position + a * e + b * e,
                             position + a * o + b * e};
    for (int i = 0; i < 4; ++i)
    {
        const std::optional<Vec2> screen = view.WorldToScreen(corners[i]);
        if (!screen)
        {
            return false;
        }
        out[i] = *screen;
    }
    return true;
}

// Points of the ring around `axis` and whether each segment faces the camera.
void RingPoints(const SceneView& view, Vec3 position, Vec3 u, Vec3 v, f32 radius,
                std::vector<std::pair<Vec2, Vec2>>& front)
{
    front.clear();
    const Vec3 toCamera = Normalize(view.GetCameraPosition() - position);
    for (u32 i = 0; i < kRingSegments; ++i)
    {
        const f32 t0 = math::kTwoPi * static_cast<f32>(i) / kRingSegments;
        const f32 t1 = math::kTwoPi * static_cast<f32>(i + 1) / kRingSegments;
        const Vec3 p0 = position + (u * std::cos(t0) + v * std::sin(t0)) * radius;
        const Vec3 p1 = position + (u * std::cos(t1) + v * std::sin(t1)) * radius;
        const Vec3 middle = (p0 + p1) * 0.5f - position;
        if (Dot(middle, toCamera) < -0.02f * radius)
        {
            continue; // the far half of the ring
        }
        Vec2 a;
        Vec2 b;
        if (view.ProjectSegment(p0, p1, a, b))
        {
            front.emplace_back(a, b);
        }
    }
}

void OtherAxes(const Vec3 (&axes)[3], int axis, Vec3& u, Vec3& v)
{
    u = axes[(axis + 1) % 3];
    v = axes[(axis + 2) % 3];
}

} // namespace

Gizmo::Axes Gizmo::GetAxes(Quat rotation) const
{
    Axes axes{{{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
    if (space == GizmoSpace::Local || mode == GizmoMode::Scale)
    {
        for (Vec3& axis : axes.axis)
        {
            axis = Normalize(rotation * axis);
        }
    }
    return axes;
}

f32 Gizmo::WorldSize(const SceneView& view, Vec3 position) const
{
    return sizePixels / view.PixelsPerUnit(position);
}

GizmoHandle Gizmo::HitTest(const SceneView& view, Vec3 position, Quat rotation, Vec2 mouse) const
{
    const std::optional<Vec2> center = view.WorldToScreen(position);
    if (!center)
    {
        return GizmoHandle::None;
    }
    const f32 size = WorldSize(view, position);
    const Axes axes = GetAxes(rotation);

    if (mode == GizmoMode::Rotate)
    {
        GizmoHandle best = GizmoHandle::None;
        f32 bestDistance = kHitPixels;
        std::vector<std::pair<Vec2, Vec2>> segments;
        for (int i = 0; i < 3; ++i)
        {
            Vec3 u;
            Vec3 v;
            OtherAxes(axes.axis, i, u, v);
            RingPoints(view, position, u, v, size, segments);
            for (const auto& [a, b] : segments)
            {
                const f32 distance = DistanceToSegment(mouse, a, b);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = kAxisHandles[i];
                }
            }
        }
        const f32 viewRadius = sizePixels * kViewRingScale;
        const f32 viewDistance = std::abs(Length(mouse - *center) - viewRadius);
        if (viewDistance < bestDistance)
        {
            best = GizmoHandle::View;
        }
        return best;
    }

    // Translate and scale: the centre, then the axes, then (translate) the planes.
    if (Length(mouse - *center) < (mode == GizmoMode::Scale ? 9.0f : kHitPixels))
    {
        return GizmoHandle::View;
    }
    GizmoHandle best = GizmoHandle::None;
    f32 bestDistance = kHitPixels;
    for (int i = 0; i < 3; ++i)
    {
        Vec2 a;
        Vec2 b;
        if (!view.ProjectSegment(position, position + axes.axis[i] * size, a, b) || Length(b - a) < 8.0f)
        {
            continue;
        }
        const f32 distance = DistanceToSegment(mouse, a, b);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = kAxisHandles[i];
        }
    }
    if (best != GizmoHandle::None || mode != GizmoMode::Translate)
    {
        return best;
    }
    for (int i = 0; i < 3; ++i)
    {
        Vec2 quad[4];
        if (PlaneQuad(view, position, axes.axis[kPlaneAxes[i][0]], axes.axis[kPlaneAxes[i][1]], size, quad) &&
            PointInConvex(mouse, quad, 4))
        {
            return kPlaneHandles[i];
        }
    }
    return GizmoHandle::None;
}

bool Gizmo::Update(const SceneView& view, Vec3 position, Quat rotation, const GizmoInput& input,
                   GizmoDelta& delta, bool& started, bool& finished)
{
    started = false;
    finished = false;
    delta = GizmoDelta{};

    if (m_active != GizmoHandle::None)
    {
        if (!input.mouseDown)
        {
            finished = true;
            delta = m_lastDelta;
            m_active = GizmoHandle::None;
            m_hovered = HitTest(view, position, rotation, input.mouse);
            return false;
        }
        delta = ComputeDelta(view, input.mouse, input.snap);
        m_lastDelta = delta;
        return true;
    }

    m_hovered =
        view.Contains(input.mouse) ? HitTest(view, position, rotation, input.mouse) : GizmoHandle::None;
    if (!input.mousePressed || m_hovered == GizmoHandle::None)
    {
        return false;
    }

    // Start a drag.
    m_active = m_hovered;
    m_startPosition = position;
    m_startRotation = rotation;
    m_startAxes = GetAxes(rotation);
    m_startSize = WorldSize(view, position);
    m_startMouse = input.mouse;
    m_lastDelta = GizmoDelta{};

    const Ray ray = view.ScreenToRay(input.mouse);
    const int axis = AxisIndex(m_active);
    const int plane = PlaneIndex(m_active);
    if (axis >= 0 && mode != GizmoMode::Rotate)
    {
        m_startParam = ClosestPointOnLine(position, m_startAxes.axis[axis], ray).value_or(0.0f);
        if (mode == GizmoMode::Scale && std::abs(m_startParam) < 0.2f * m_startSize)
        {
            m_startParam = m_startParam < 0.0f ? -0.2f * m_startSize : 0.2f * m_startSize;
        }
    }
    else
    {
        Vec3 normal = view.GetCameraForward();
        if (plane >= 0)
        {
            normal = Normalize(
                Cross(m_startAxes.axis[kPlaneAxes[plane][0]], m_startAxes.axis[kPlaneAxes[plane][1]]));
        }
        else if (axis >= 0) // rotate ring
        {
            normal = m_startAxes.axis[axis];
        }
        const std::optional<f32> t = IntersectRayPlane(ray, position, normal);
        m_startHit = t ? ray.At(*t) : position;
    }
    started = true;
    return true;
}

GizmoDelta Gizmo::ComputeDelta(const SceneView& view, Vec2 mouse, bool snap) const
{
    GizmoDelta delta = m_lastDelta;
    const Ray ray = view.ScreenToRay(mouse);
    const int axis = AxisIndex(m_active);
    const int plane = PlaneIndex(m_active);

    switch (mode)
    {
    case GizmoMode::Translate:
    {
        if (axis >= 0)
        {
            const std::optional<f32> t = ClosestPointOnLine(m_startPosition, m_startAxes.axis[axis], ray);
            if (!t)
            {
                return delta;
            }
            f32 distance = *t - m_startParam;
            if (snap)
            {
                distance = Snap(distance, translateSnap);
            }
            delta.translation = m_startAxes.axis[axis] * distance;
            return delta;
        }
        Vec3 normal = view.GetCameraForward();
        if (plane >= 0)
        {
            normal = Normalize(
                Cross(m_startAxes.axis[kPlaneAxes[plane][0]], m_startAxes.axis[kPlaneAxes[plane][1]]));
        }
        const std::optional<f32> t = IntersectRayPlane(ray, m_startPosition, normal);
        if (!t)
        {
            return delta;
        }
        Vec3 move = ray.At(*t) - m_startHit;
        if (snap)
        {
            if (plane >= 0)
            {
                const Vec3 a = m_startAxes.axis[kPlaneAxes[plane][0]];
                const Vec3 b = m_startAxes.axis[kPlaneAxes[plane][1]];
                move = a * Snap(Dot(move, a), translateSnap) + b * Snap(Dot(move, b), translateSnap);
            }
            else
            {
                move = {Snap(move.x, translateSnap), Snap(move.y, translateSnap),
                        Snap(move.z, translateSnap)};
            }
        }
        delta.translation = move;
        return delta;
    }

    case GizmoMode::Rotate:
    {
        f32 angle = 0.0f;
        Vec3 rotationAxis = view.GetCameraForward();
        if (axis >= 0)
        {
            rotationAxis = m_startAxes.axis[axis];
            const std::optional<f32> t = IntersectRayPlane(ray, m_startPosition, rotationAxis);
            if (std::abs(Dot(ray.direction, rotationAxis)) < 0.08f || !t)
            {
                // Ring seen edge-on: turn with the horizontal mouse movement instead.
                angle = (mouse.x - m_startMouse.x) * 0.01f;
            }
            else
            {
                const Vec3 v0 = m_startHit - m_startPosition;
                const Vec3 v1 = ray.At(*t) - m_startPosition;
                angle = std::atan2(Dot(rotationAxis, Cross(v0, v1)), Dot(v0, v1));
            }
        }
        else
        {
            const std::optional<Vec2> center = view.WorldToScreen(m_startPosition);
            if (!center)
            {
                return delta;
            }
            const Vec2 a = m_startMouse - *center;
            const Vec2 b = mouse - *center;
            // Screen y points down, so increasing screen angles turn clockwise as seen by the viewer, which
            // is a positive turn about the view direction.
            angle = std::atan2(b.y, b.x) - std::atan2(a.y, a.x);
        }
        if (snap)
        {
            angle = Snap(angle, math::ToRadians(rotateSnapDegrees));
        }
        delta.rotation = Quat::FromAxisAngle(rotationAxis, angle);
        return delta;
    }

    case GizmoMode::Scale:
    {
        f32 factor = 1.0f;
        if (axis >= 0)
        {
            const std::optional<f32> t = ClosestPointOnLine(m_startPosition, m_startAxes.axis[axis], ray);
            if (!t)
            {
                return delta;
            }
            factor = *t / m_startParam;
        }
        else
        {
            factor = 1.0f + ((mouse.x - m_startMouse.x) - (mouse.y - m_startMouse.y)) / 100.0f;
        }
        if (snap)
        {
            factor = Snap(factor, scaleSnap);
        }
        if (std::abs(factor) < 0.001f)
        {
            factor = factor < 0.0f ? -0.001f : 0.001f;
        }
        delta.scale = Vec3::One();
        if (axis >= 0)
        {
            delta.scale[static_cast<usize>(axis)] = factor;
        }
        else
        {
            delta.scale = {factor, factor, factor};
        }
        return delta;
    }
    }
    return delta;
}

void Gizmo::Draw(const SceneView& view, Vec3 position, Quat rotation, GizmoDrawList& out) const
{
    const std::optional<Vec2> center = view.WorldToScreen(position);
    if (!center)
    {
        return;
    }
    const f32 size = WorldSize(view, position);
    const Axes axes =
        m_active != GizmoHandle::None && mode != GizmoMode::Translate ? m_startAxes : GetAxes(rotation);
    const GizmoHandle highlighted = m_active != GizmoHandle::None ? m_active : m_hovered;
    const auto colorOf = [&](GizmoHandle handle, u32 base)
    { return handle == highlighted ? kHighlight : base; };

    if (mode == GizmoMode::Rotate)
    {
        out.circles.push_back({*center, sizePixels, MakeColor(255, 255, 255, 50), false, 1.0f});
        std::vector<std::pair<Vec2, Vec2>> segments;
        for (int i = 0; i < 3; ++i)
        {
            Vec3 u;
            Vec3 v;
            OtherAxes(axes.axis, i, u, v);
            RingPoints(view, position, u, v, size, segments);
            const u32 color = colorOf(kAxisHandles[i], kAxisColors[i]);
            for (const auto& [a, b] : segments)
            {
                out.lines.push_back({a, b, color, 2.5f});
            }
        }
        out.circles.push_back(
            {*center, sizePixels * kViewRingScale, colorOf(GizmoHandle::View, kViewColor), false, 2.0f});
        if (m_active != GizmoHandle::None)
        {
            // A dot marks the centre of the turn.
            out.circles.push_back({*center, 3.0f, kHighlight, true, 1.0f});
        }
        return;
    }

    // Translate and scale.
    if (mode == GizmoMode::Translate)
    {
        for (int i = 0; i < 3; ++i)
        {
            Vec2 quad[4];
            const Vec3 a = axes.axis[kPlaneAxes[i][0]];
            const Vec3 b = axes.axis[kPlaneAxes[i][1]];
            if (!PlaneQuad(view, position, a, b, size, quad))
            {
                continue;
            }
            const bool hot = kPlaneHandles[i] == highlighted;
            // The plane's colour is the axis it is perpendicular to.
            GizmoDrawList::Polygon polygon;
            for (int c = 0; c < 4; ++c)
            {
                polygon.points[c] = quad[c];
            }
            polygon.count = 4;
            polygon.color = hot ? WithAlpha(kHighlight, 150) : WithAlpha(kAxisColors[i], 70);
            out.polygons.push_back(polygon);
            for (int c = 0; c < 4; ++c)
            {
                out.lines.push_back({quad[c], quad[(c + 1) % 4], hot ? kHighlight : kAxisColors[i], 1.0f});
            }
        }
    }

    for (int i = 0; i < 3; ++i)
    {
        Vec2 a;
        Vec2 b;
        if (!view.ProjectSegment(position, position + axes.axis[i] * size, a, b) || Length(b - a) < 8.0f)
        {
            continue;
        }
        const u32 color = colorOf(kAxisHandles[i], kAxisColors[i]);
        out.lines.push_back({a, b, color, 3.0f});
        const Vec2 direction = Normalize(b - a);
        const Vec2 side = {-direction.y, direction.x};
        if (mode == GizmoMode::Translate)
        {
            GizmoDrawList::Polygon arrow;
            arrow.points[0] = b + direction * 14.0f;
            arrow.points[1] = b + side * 6.0f;
            arrow.points[2] = b - side * 6.0f;
            arrow.count = 3;
            arrow.color = color;
            out.polygons.push_back(arrow);
        }
        else
        {
            GizmoDrawList::Polygon box;
            const f32 h = 5.5f;
            box.points[0] = b + (direction + side) * h;
            box.points[1] = b + (direction - side) * h;
            box.points[2] = b + (-direction - side) * h;
            box.points[3] = b + (-direction + side) * h;
            box.count = 4;
            box.color = color;
            out.polygons.push_back(box);
        }
    }

    const u32 centerColor = colorOf(GizmoHandle::View, kViewColor);
    if (mode == GizmoMode::Scale)
    {
        GizmoDrawList::Polygon box;
        const f32 h = 7.0f;
        box.points[0] = *center + Vec2{-h, -h};
        box.points[1] = *center + Vec2{h, -h};
        box.points[2] = *center + Vec2{h, h};
        box.points[3] = *center + Vec2{-h, h};
        box.count = 4;
        box.color = centerColor;
        out.polygons.push_back(box);
    }
    else
    {
        out.circles.push_back({*center, 6.0f, centerColor, highlighted == GizmoHandle::View, 2.0f});
    }
}

} // namespace aether::editor
