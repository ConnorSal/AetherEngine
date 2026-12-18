#pragma once

#include <aether/core/Types.h>

#include <algorithm>
#include <cmath>

// Math conventions (see docs/architecture.md):
//   right-handed, +Y up, -Z forward (matches glTF), angles in radians,
//   column vectors (v' = M * v), matrices stored column-major, clip-space depth in [0, 1] (D3D12).

namespace aether::math
{

inline constexpr f32 kPi = 3.14159265358979323846f;
inline constexpr f32 kTwoPi = 2.0f * kPi;
inline constexpr f32 kHalfPi = 0.5f * kPi;
inline constexpr f32 kEpsilon = 1e-6f;

constexpr f32 ToRadians(f32 degrees)
{
    return degrees * (kPi / 180.0f);
}

constexpr f32 ToDegrees(f32 radians)
{
    return radians * (180.0f / kPi);
}

template<typename T>
constexpr T Clamp(T value, T lo, T hi)
{
    return value < lo ? lo : (value > hi ? hi : value);
}

constexpr f32 Lerp(f32 a, f32 b, f32 t)
{
    return a + (b - a) * t;
}

inline bool ApproxEqual(f32 a, f32 b, f32 epsilon = 1e-5f)
{
    return std::fabs(a - b) <= epsilon * std::max({1.0f, std::fabs(a), std::fabs(b)});
}

} // namespace aether::math
