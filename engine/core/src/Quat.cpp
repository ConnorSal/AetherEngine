#include <aether/math/Quat.h>

#include <cmath>

namespace aether
{

Quat Quat::FromAxisAngle(Vec3 axis, f32 radians)
{
    const Vec3 n = Normalize(axis);
    const f32 half = 0.5f * radians;
    const f32 s = std::sin(half);
    return {n.x * s, n.y * s, n.z * s, std::cos(half)};
}

Quat Quat::FromEuler(f32 pitch, f32 yaw, f32 roll)
{
    const Quat qYaw = FromAxisAngle(Vec3::Up(), yaw);
    const Quat qPitch = FromAxisAngle(Vec3::Right(), pitch);
    const Quat qRoll = FromAxisAngle({0.0f, 0.0f, 1.0f}, roll);
    return qYaw * qPitch * qRoll;
}

Vec3 Quat::ToEuler() const
{
    // Inverse of FromEuler: R = Ry(yaw) * Rx(pitch) * Rz(roll).
    const f32 m12 = 2.0f * (y * z - w * x);
    const f32 m02 = 2.0f * (x * z + w * y);
    const f32 m22 = 1.0f - 2.0f * (x * x + y * y);
    const f32 m10 = 2.0f * (x * y + w * z);
    const f32 m11 = 1.0f - 2.0f * (x * x + z * z);

    const f32 pitch = std::asin(math::Clamp(-m12, -1.0f, 1.0f));
    if (std::fabs(m12) < 0.9999f)
    {
        return {pitch, std::atan2(m02, m22), std::atan2(m10, m11)};
    }
    // Gimbal lock: pitch is +-90 degrees, so yaw and roll share an axis. Put it all in yaw.
    const f32 m00 = 1.0f - 2.0f * (y * y + z * z);
    const f32 m20 = 2.0f * (x * z - w * y);
    return {pitch, std::atan2(-m20, m00), 0.0f};
}

Quat Normalize(Quat q)
{
    const f32 lengthSq = Dot(q, q);
    if (lengthSq <= math::kEpsilon * math::kEpsilon)
    {
        return Quat::Identity();
    }
    const f32 inv = 1.0f / std::sqrt(lengthSq);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

Quat Inverse(Quat q)
{
    const f32 lengthSq = Dot(q, q);
    if (lengthSq <= math::kEpsilon * math::kEpsilon)
    {
        return Quat::Identity();
    }
    const Quat c = Conjugate(q);
    const f32 inv = 1.0f / lengthSq;
    return {c.x * inv, c.y * inv, c.z * inv, c.w * inv};
}

Quat Slerp(Quat a, Quat b, f32 t)
{
    f32 cosTheta = Dot(a, b);
    if (cosTheta < 0.0f)
    {
        b = {-b.x, -b.y, -b.z, -b.w};
        cosTheta = -cosTheta;
    }

    if (cosTheta > 0.9995f)
    {
        // Nearly parallel: normalized lerp avoids dividing by a tiny sine.
        return Normalize(Quat{math::Lerp(a.x, b.x, t), math::Lerp(a.y, b.y, t), math::Lerp(a.z, b.z, t),
                              math::Lerp(a.w, b.w, t)});
    }

    const f32 theta = std::acos(cosTheta);
    const f32 sinTheta = std::sin(theta);
    const f32 wa = std::sin((1.0f - t) * theta) / sinTheta;
    const f32 wb = std::sin(t * theta) / sinTheta;
    return {wa * a.x + wb * b.x, wa * a.y + wb * b.y, wa * a.z + wb * b.z, wa * a.w + wb * b.w};
}

bool ApproxEqual(Quat a, Quat b, f32 eps)
{
    return std::fabs(std::fabs(Dot(Normalize(a), Normalize(b))) - 1.0f) <= eps;
}

} // namespace aether
