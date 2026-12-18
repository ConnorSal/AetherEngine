#pragma once

#include <aether/math/Vec.h>

namespace aether
{

// Unit quaternion rotation, stored as (x, y, z, w) with w the scalar part.
struct Quat
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 1.0f;

    constexpr Quat() = default;
    constexpr Quat(f32 x_, f32 y_, f32 z_, f32 w_)
        : x(x_)
        , y(y_)
        , z(z_)
        , w(w_)
    {
    }

    static constexpr Quat Identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }

    // Rotation of `radians` around `axis` (normalized internally), counter-clockwise looking down the axis.
    static Quat FromAxisAngle(Vec3 axis, f32 radians);

    // Euler angles in radians: pitch about X, yaw about Y, roll about Z, applied in the order Z, X, Y
    // (roll first, then pitch, then yaw), the usual order for a Y-up camera or character.
    static Quat FromEuler(f32 pitch, f32 yaw, f32 roll);
    static Quat FromEuler(Vec3 pitchYawRoll)
    {
        return FromEuler(pitchYawRoll.x, pitchYawRoll.y, pitchYawRoll.z);
    }
    Vec3 ToEuler() const;

    friend constexpr Quat operator*(Quat a, Quat b)
    {
        return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
    }
    friend constexpr bool operator==(Quat, Quat) = default;

    // Rotates a vector.
    friend constexpr Vec3 operator*(Quat q, Vec3 v)
    {
        const Vec3 u{q.x, q.y, q.z};
        const Vec3 t = 2.0f * Cross(u, v);
        return v + q.w * t + Cross(u, t);
    }
};

constexpr f32 Dot(Quat a, Quat b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

constexpr Quat Conjugate(Quat q)
{
    return {-q.x, -q.y, -q.z, q.w};
}

Quat Normalize(Quat q);
Quat Inverse(Quat q);

// Spherical interpolation along the shortest arc.
Quat Slerp(Quat a, Quat b, f32 t);

// True when both represent the same rotation (q and -q are equal rotations).
bool ApproxEqual(Quat a, Quat b, f32 eps = 1e-5f);

} // namespace aether
