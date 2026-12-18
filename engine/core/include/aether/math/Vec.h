#pragma once

#include <aether/math/Common.h>

namespace aether
{

struct Vec2
{
    f32 x = 0.0f;
    f32 y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(f32 x_, f32 y_)
        : x(x_)
        , y(y_)
    {
    }
    constexpr explicit Vec2(f32 s)
        : x(s)
        , y(s)
    {
    }

    constexpr f32& operator[](usize i) { return (&x)[i]; }
    constexpr f32 operator[](usize i) const { return (&x)[i]; }

    constexpr Vec2 operator-() const { return {-x, -y}; }
    constexpr Vec2& operator+=(Vec2 o)
    {
        x += o.x;
        y += o.y;
        return *this;
    }
    constexpr Vec2& operator-=(Vec2 o)
    {
        x -= o.x;
        y -= o.y;
        return *this;
    }
    constexpr Vec2& operator*=(f32 s)
    {
        x *= s;
        y *= s;
        return *this;
    }
    constexpr Vec2& operator/=(f32 s)
    {
        x /= s;
        y /= s;
        return *this;
    }
    friend constexpr Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
    friend constexpr Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
    friend constexpr Vec2 operator*(Vec2 a, Vec2 b) { return {a.x * b.x, a.y * b.y}; }
    friend constexpr Vec2 operator*(Vec2 a, f32 s) { return {a.x * s, a.y * s}; }
    friend constexpr Vec2 operator*(f32 s, Vec2 a) { return {a.x * s, a.y * s}; }
    friend constexpr Vec2 operator/(Vec2 a, f32 s) { return {a.x / s, a.y / s}; }
    friend constexpr bool operator==(Vec2, Vec2) = default;

    static constexpr Vec2 Zero() { return {0.0f, 0.0f}; }
    static constexpr Vec2 One() { return {1.0f, 1.0f}; }
};

struct Vec3
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(f32 x_, f32 y_, f32 z_)
        : x(x_)
        , y(y_)
        , z(z_)
    {
    }
    constexpr explicit Vec3(f32 s)
        : x(s)
        , y(s)
        , z(s)
    {
    }
    constexpr Vec3(Vec2 xy, f32 z_)
        : x(xy.x)
        , y(xy.y)
        , z(z_)
    {
    }

    constexpr f32& operator[](usize i) { return (&x)[i]; }
    constexpr f32 operator[](usize i) const { return (&x)[i]; }

    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3& operator+=(Vec3 o)
    {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
    constexpr Vec3& operator-=(Vec3 o)
    {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        return *this;
    }
    constexpr Vec3& operator*=(f32 s)
    {
        x *= s;
        y *= s;
        z *= s;
        return *this;
    }
    constexpr Vec3& operator/=(f32 s)
    {
        x /= s;
        y /= s;
        z /= s;
        return *this;
    }
    friend constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
    friend constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    friend constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
    friend constexpr Vec3 operator*(Vec3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
    friend constexpr Vec3 operator*(f32 s, Vec3 a) { return {a.x * s, a.y * s, a.z * s}; }
    friend constexpr Vec3 operator/(Vec3 a, f32 s) { return {a.x / s, a.y / s, a.z / s}; }
    friend constexpr bool operator==(Vec3, Vec3) = default;

    constexpr Vec2 XY() const { return {x, y}; }

    static constexpr Vec3 Zero() { return {0.0f, 0.0f, 0.0f}; }
    static constexpr Vec3 One() { return {1.0f, 1.0f, 1.0f}; }
    static constexpr Vec3 Right() { return {1.0f, 0.0f, 0.0f}; }
    static constexpr Vec3 Up() { return {0.0f, 1.0f, 0.0f}; }
    static constexpr Vec3 Forward() { return {0.0f, 0.0f, -1.0f}; }
};

struct Vec4
{
    f32 x = 0.0f;
    f32 y = 0.0f;
    f32 z = 0.0f;
    f32 w = 0.0f;

    constexpr Vec4() = default;
    constexpr Vec4(f32 x_, f32 y_, f32 z_, f32 w_)
        : x(x_)
        , y(y_)
        , z(z_)
        , w(w_)
    {
    }
    constexpr explicit Vec4(f32 s)
        : x(s)
        , y(s)
        , z(s)
        , w(s)
    {
    }
    constexpr Vec4(Vec3 xyz, f32 w_)
        : x(xyz.x)
        , y(xyz.y)
        , z(xyz.z)
        , w(w_)
    {
    }

    constexpr f32& operator[](usize i) { return (&x)[i]; }
    constexpr f32 operator[](usize i) const { return (&x)[i]; }

    constexpr Vec4 operator-() const { return {-x, -y, -z, -w}; }
    constexpr Vec4& operator+=(Vec4 o)
    {
        x += o.x;
        y += o.y;
        z += o.z;
        w += o.w;
        return *this;
    }
    constexpr Vec4& operator-=(Vec4 o)
    {
        x -= o.x;
        y -= o.y;
        z -= o.z;
        w -= o.w;
        return *this;
    }
    constexpr Vec4& operator*=(f32 s)
    {
        x *= s;
        y *= s;
        z *= s;
        w *= s;
        return *this;
    }
    friend constexpr Vec4 operator+(Vec4 a, Vec4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
    friend constexpr Vec4 operator-(Vec4 a, Vec4 b) { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }
    friend constexpr Vec4 operator*(Vec4 a, Vec4 b) { return {a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w}; }
    friend constexpr Vec4 operator*(Vec4 a, f32 s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
    friend constexpr Vec4 operator*(f32 s, Vec4 a) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
    friend constexpr Vec4 operator/(Vec4 a, f32 s) { return {a.x / s, a.y / s, a.z / s, a.w / s}; }
    friend constexpr bool operator==(Vec4, Vec4) = default;

    constexpr Vec3 XYZ() const { return {x, y, z}; }
};

// Free functions ----------------------------------------------------------------------------------------

constexpr f32 Dot(Vec2 a, Vec2 b)
{
    return a.x * b.x + a.y * b.y;
}
constexpr f32 Dot(Vec3 a, Vec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
constexpr f32 Dot(Vec4 a, Vec4 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

constexpr Vec3 Cross(Vec3 a, Vec3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// 2D cross product (z of the 3D cross product).
constexpr f32 Cross(Vec2 a, Vec2 b)
{
    return a.x * b.y - a.y * b.x;
}

template<typename V>
constexpr f32 LengthSquared(V v)
{
    return Dot(v, v);
}

template<typename V>
inline f32 Length(V v)
{
    return std::sqrt(Dot(v, v));
}

template<typename V>
inline f32 Distance(V a, V b)
{
    return Length(a - b);
}

// Returns the zero vector for vectors too short to normalize.
template<typename V>
inline V Normalize(V v)
{
    const f32 lengthSq = Dot(v, v);
    return lengthSq > math::kEpsilon * math::kEpsilon ? v * (1.0f / std::sqrt(lengthSq)) : V{};
}

template<typename V>
constexpr V Lerp(V a, V b, f32 t)
{
    return a + (b - a) * t;
}

inline Vec2 Min(Vec2 a, Vec2 b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y)};
}
inline Vec2 Max(Vec2 a, Vec2 b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y)};
}
inline Vec3 Min(Vec3 a, Vec3 b)
{
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline Vec3 Max(Vec3 a, Vec3 b)
{
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

inline bool ApproxEqual(Vec2 a, Vec2 b, f32 eps = 1e-5f)
{
    return math::ApproxEqual(a.x, b.x, eps) && math::ApproxEqual(a.y, b.y, eps);
}
inline bool ApproxEqual(Vec3 a, Vec3 b, f32 eps = 1e-5f)
{
    return math::ApproxEqual(a.x, b.x, eps) && math::ApproxEqual(a.y, b.y, eps) &&
           math::ApproxEqual(a.z, b.z, eps);
}
inline bool ApproxEqual(Vec4 a, Vec4 b, f32 eps = 1e-5f)
{
    return math::ApproxEqual(a.x, b.x, eps) && math::ApproxEqual(a.y, b.y, eps) &&
           math::ApproxEqual(a.z, b.z, eps) && math::ApproxEqual(a.w, b.w, eps);
}

static_assert(sizeof(Vec2) == 8 && sizeof(Vec3) == 12 && sizeof(Vec4) == 16,
              "vectors must be tightly packed");

} // namespace aether
