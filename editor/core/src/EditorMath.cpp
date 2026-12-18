#include <aether/editor/EditorMath.h>

#include <algorithm>
#include <cmath>

namespace aether::editor
{

std::optional<f32> IntersectRayPlane(const Ray& ray, Vec3 planePoint, Vec3 planeNormal)
{
    const f32 denominator = Dot(planeNormal, ray.direction);
    if (std::abs(denominator) < 1e-6f)
    {
        return std::nullopt;
    }
    const f32 t = Dot(planeNormal, planePoint - ray.origin) / denominator;
    if (t < 0.0f)
    {
        return std::nullopt;
    }
    return t;
}

std::optional<f32> IntersectRayAabb(const Ray& ray, const Aabb& box)
{
    f32 tMin = 0.0f;
    f32 tMax = 1e30f;
    for (usize axis = 0; axis < 3; ++axis)
    {
        const f32 origin = ray.origin[axis];
        const f32 direction = ray.direction[axis];
        if (std::abs(direction) < 1e-12f)
        {
            if (origin < box.min[axis] || origin > box.max[axis])
            {
                return std::nullopt;
            }
            continue;
        }
        f32 t0 = (box.min[axis] - origin) / direction;
        f32 t1 = (box.max[axis] - origin) / direction;
        if (t0 > t1)
        {
            std::swap(t0, t1);
        }
        tMin = std::max(tMin, t0);
        tMax = std::min(tMax, t1);
        if (tMin > tMax)
        {
            return std::nullopt;
        }
    }
    return tMin;
}

std::optional<f32> IntersectRayOrientedBox(const Ray& ray, const Aabb& localBox, const Mat4& world)
{
    const Mat4 inverse = Inverse(world);
    Ray local;
    local.origin = TransformPoint(inverse, ray.origin);
    const Vec3 direction = TransformDirection(inverse, ray.direction);
    const f32 length = Length(direction);
    if (length < 1e-12f)
    {
        return std::nullopt;
    }
    local.direction = direction / length;
    const std::optional<f32> t = IntersectRayAabb(local, localBox);
    if (!t)
    {
        return std::nullopt;
    }
    // Back to world units: one unit along the local ray is 1/length world units.
    return *t / length;
}

std::optional<f32> ClosestPointOnLine(Vec3 lineOrigin, Vec3 lineDirection, const Ray& ray)
{
    // Closest points between the lines P(s) = lineOrigin + s * d1 and Q(t) = ray.origin + t * d2.
    const Vec3 d1 = lineDirection;
    const Vec3 d2 = ray.direction;
    const Vec3 r = lineOrigin - ray.origin;
    const f32 a = Dot(d1, d1);
    const f32 b = Dot(d1, d2);
    const f32 c = Dot(d2, d2);
    const f32 d = Dot(d1, r);
    const f32 e = Dot(d2, r);
    const f32 denominator = a * c - b * b;
    if (std::abs(denominator) < 1e-6f * a * c)
    {
        return std::nullopt;
    }
    return (b * e - c * d) / denominator;
}

f32 DistanceToSegment(Vec2 p, Vec2 a, Vec2 b)
{
    const Vec2 ab = b - a;
    const f32 lengthSq = Dot(ab, ab);
    const f32 t = lengthSq > 1e-12f ? std::clamp(Dot(p - a, ab) / lengthSq, 0.0f, 1.0f) : 0.0f;
    return Length(p - (a + ab * t));
}

SceneView::SceneView(const Mat4& view, const Mat4& projection, Vec2 viewportMin, Vec2 viewportSize)
    : m_view(view)
    , m_projection(projection)
    , m_viewProjection(projection * view)
    , m_viewportMin(viewportMin)
    , m_viewportSize({std::max(viewportSize.x, 1.0f), std::max(viewportSize.y, 1.0f)})
{
    m_inverseViewProjection = Inverse(m_viewProjection);
    const Mat4 cameraWorld = Inverse(view);
    m_cameraPosition = TransformPoint(cameraWorld, Vec3::Zero());
    m_cameraForward = Normalize(TransformDirection(cameraWorld, {0.0f, 0.0f, -1.0f}));
    m_cameraRight = Normalize(TransformDirection(cameraWorld, {1.0f, 0.0f, 0.0f}));
    m_cameraUp = Normalize(TransformDirection(cameraWorld, {0.0f, 1.0f, 0.0f}));
}

bool SceneView::Contains(Vec2 screen) const
{
    return screen.x >= m_viewportMin.x && screen.y >= m_viewportMin.y &&
           screen.x < m_viewportMin.x + m_viewportSize.x && screen.y < m_viewportMin.y + m_viewportSize.y;
}

Vec2 SceneView::ClipToScreen(Vec4 clip) const
{
    const f32 invW = 1.0f / clip.w;
    const f32 ndcX = clip.x * invW;
    const f32 ndcY = clip.y * invW;
    return {m_viewportMin.x + (ndcX * 0.5f + 0.5f) * m_viewportSize.x,
            m_viewportMin.y + (0.5f - ndcY * 0.5f) * m_viewportSize.y};
}

std::optional<Vec2> SceneView::WorldToScreen(Vec3 world) const
{
    const Vec4 clip = m_viewProjection * Vec4(world, 1.0f);
    if (clip.z < 0.0f || clip.w <= 1e-6f)
    {
        return std::nullopt; // behind the near plane (depth runs 0..1)
    }
    return ClipToScreen(clip);
}

Ray SceneView::ScreenToRay(Vec2 screen) const
{
    const f32 ndcX = (screen.x - m_viewportMin.x) / m_viewportSize.x * 2.0f - 1.0f;
    const f32 ndcY = 1.0f - (screen.y - m_viewportMin.y) / m_viewportSize.y * 2.0f;
    const Vec3 nearPoint = TransformPoint(m_inverseViewProjection, {ndcX, ndcY, 0.0f});
    const Vec3 farPoint = TransformPoint(m_inverseViewProjection, {ndcX, ndcY, 1.0f});
    return {nearPoint, Normalize(farPoint - nearPoint)};
}

f32 SceneView::PixelsPerUnit(Vec3 world) const
{
    // Measure a unit step across the view at the point's depth.
    const Vec4 a = m_viewProjection * Vec4(world, 1.0f);
    const Vec4 b = m_viewProjection * Vec4(world + m_cameraRight, 1.0f);
    if (a.w <= 1e-6f || b.w <= 1e-6f)
    {
        return 1.0f;
    }
    const f32 dx = (b.x / b.w - a.x / a.w) * 0.5f * m_viewportSize.x;
    const f32 dy = (b.y / b.w - a.y / a.w) * 0.5f * m_viewportSize.y;
    return std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
}

bool SceneView::ProjectSegment(Vec3 a, Vec3 b, Vec2& screenA, Vec2& screenB) const
{
    Vec4 clipA = m_viewProjection * Vec4(a, 1.0f);
    Vec4 clipB = m_viewProjection * Vec4(b, 1.0f);
    // Clip against the near plane, z >= 0 (a small margin keeps w away from zero).
    constexpr f32 kMargin = 1e-5f;
    const f32 da = clipA.z - kMargin;
    const f32 db = clipB.z - kMargin;
    if (da < 0.0f && db < 0.0f)
    {
        return false;
    }
    if (da < 0.0f)
    {
        clipA = Lerp(clipA, clipB, da / (da - db));
    }
    else if (db < 0.0f)
    {
        clipB = Lerp(clipB, clipA, db / (db - da));
    }
    if (clipA.w <= 1e-6f || clipB.w <= 1e-6f)
    {
        return false;
    }
    screenA = ClipToScreen(clipA);
    screenB = ClipToScreen(clipB);
    return true;
}

void DecomposeWorld(const Mat4& world, Vec3& position, Quat& rotation)
{
    Vec3 scale;
    Decompose(world, position, rotation, scale);
}

} // namespace aether::editor
