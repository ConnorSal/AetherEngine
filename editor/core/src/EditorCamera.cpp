#include <aether/editor/EditorCamera.h>
#include <aether/math/Common.h>

#include <algorithm>
#include <cmath>

namespace aether::editor
{
namespace
{
constexpr f32 kMaxPitch = math::kHalfPi - 0.01f;
constexpr f32 kMinDistance = 0.05f;
} // namespace

EditorCamera::EditorCamera()
    : m_fieldOfView(math::ToRadians(60.0f))
{
    LookAt({4.0f, 3.0f, 6.0f}, Vec3::Zero());
}

Quat EditorCamera::GetRotation() const
{
    return Quat::FromEuler(m_pitch, m_yaw, 0.0f);
}

Vec3 EditorCamera::GetForward() const
{
    return GetRotation() * Vec3{0.0f, 0.0f, -1.0f};
}

Vec3 EditorCamera::GetRight() const
{
    return GetRotation() * Vec3{1.0f, 0.0f, 0.0f};
}

Vec3 EditorCamera::GetUp() const
{
    return GetRotation() * Vec3{0.0f, 1.0f, 0.0f};
}

Vec3 EditorCamera::GetPosition() const
{
    return m_pivot - GetForward() * m_distance;
}

Mat4 EditorCamera::GetViewMatrix() const
{
    return Inverse(Mat4::TRS(GetPosition(), GetRotation(), Vec3::One()));
}

Mat4 EditorCamera::GetProjectionMatrix(f32 aspect) const
{
    return Mat4::Perspective(m_fieldOfView, std::max(aspect, 1e-3f), nearClip, farClip);
}

void EditorCamera::LookAt(Vec3 position, Vec3 target)
{
    Vec3 toTarget = target - position;
    f32 distance = Length(toTarget);
    if (distance < kMinDistance)
    {
        toTarget = {0.0f, 0.0f, -1.0f};
        distance = kMinDistance;
    }
    const Vec3 direction = toTarget / distance;
    // Forward is -Z rotated by pitch (about X) then yaw (about Y).
    m_pitch = std::clamp(std::asin(std::clamp(direction.y, -1.0f, 1.0f)), -kMaxPitch, kMaxPitch);
    m_yaw = std::atan2(-direction.x, -direction.z);
    m_pivot = target;
    m_distance = distance;
}

void EditorCamera::Look(Vec2 mouseDelta)
{
    const Vec3 position = GetPosition();
    m_yaw -= mouseDelta.x * lookSensitivity;
    m_pitch = std::clamp(m_pitch - mouseDelta.y * lookSensitivity, -kMaxPitch, kMaxPitch);
    m_pivot = position + GetForward() * m_distance;
}

void EditorCamera::Orbit(Vec2 mouseDelta)
{
    m_yaw -= mouseDelta.x * lookSensitivity;
    m_pitch = std::clamp(m_pitch - mouseDelta.y * lookSensitivity, -kMaxPitch, kMaxPitch);
}

void EditorCamera::Pan(Vec2 mouseDelta, f32 viewportHeight)
{
    // Move so the point under the mouse at the pivot's depth follows the mouse.
    const f32 unitsPerPixel =
        2.0f * m_distance * std::tan(m_fieldOfView * 0.5f) / std::max(viewportHeight, 1.0f);
    m_pivot -= GetRight() * (mouseDelta.x * unitsPerPixel);
    m_pivot += GetUp() * (mouseDelta.y * unitsPerPixel);
}

void EditorCamera::Zoom(f32 wheelSteps)
{
    const f32 factor = std::pow(0.85f, wheelSteps);
    const f32 newDistance = m_distance * factor;
    if (newDistance < kMinDistance)
    {
        // Close to the pivot: push the pivot forward instead of stopping.
        m_pivot += GetForward() * (kMinDistance * 4.0f);
        return;
    }
    m_distance = std::min(newDistance, farClip * 0.5f);
}

void EditorCamera::Fly(Vec3 move, f32 dt, bool fast)
{
    const f32 speed = flySpeed * (fast ? 3.0f : 1.0f) * dt;
    m_pivot += (GetRight() * move.x + Vec3::Up() * move.y + GetForward() * move.z) * speed;
}

void EditorCamera::Frame(Vec3 center, f32 radius)
{
    m_pivot = center;
    const f32 fit = std::max(radius, 0.1f) / std::sin(m_fieldOfView * 0.5f);
    m_distance = std::max(fit * 1.1f, kMinDistance);
}

} // namespace aether::editor
