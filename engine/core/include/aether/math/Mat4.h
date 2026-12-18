#pragma once

#include <aether/math/Quat.h>
#include <aether/math/Vec.h>

namespace aether
{

// 4x4 matrix, column-major: columns[c] is column c, so element (row r, column c) is columns[c][r].
// Matrices act on column vectors: transformed = M * v. Combine transforms right to left:
// world = parent * local, and TRS = T * R * S.
struct Mat4
{
    Vec4 columns[4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    constexpr Mat4() = default;
    constexpr Mat4(Vec4 c0, Vec4 c1, Vec4 c2, Vec4 c3)
        : columns{c0, c1, c2, c3}
    {
    }

    static constexpr Mat4 Identity() { return {}; }

    constexpr Vec4& operator[](usize column) { return columns[column]; }
    constexpr const Vec4& operator[](usize column) const { return columns[column]; }
    constexpr f32 At(usize row, usize column) const { return columns[column][row]; }

    const f32* Data() const { return &columns[0].x; }

    friend constexpr bool operator==(const Mat4&, const Mat4&) = default;

    static Mat4 Translation(Vec3 t);
    static Mat4 Scale(Vec3 s);
    static Mat4 Rotation(Quat q);
    static Mat4 TRS(Vec3 translation, Quat rotation, Vec3 scale);

    // View matrix for a camera at `eye` looking at `target`. Right-handed: the camera looks down -Z.
    static Mat4 LookAt(Vec3 eye, Vec3 target, Vec3 up);

    // Right-handed projections mapping view-space depth to [0, 1] (near -> 0, far -> 1), as D3D12 expects.
    static Mat4 Perspective(f32 verticalFovRadians, f32 aspect, f32 nearZ, f32 farZ);
    static Mat4 Orthographic(f32 left, f32 right, f32 bottom, f32 top, f32 nearZ, f32 farZ);
};

Mat4 operator*(const Mat4& a, const Mat4& b);
Vec4 operator*(const Mat4& m, Vec4 v);

Mat4 Transpose(const Mat4& m);

// General inverse. Returns the identity when the matrix is singular.
Mat4 Inverse(const Mat4& m);

Vec3 TransformPoint(const Mat4& m, Vec3 p);     // w = 1, with perspective divide
Vec3 TransformDirection(const Mat4& m, Vec3 d); // w = 0

// Splits an affine TRS matrix (no shear) back into its parts.
void Decompose(const Mat4& m, Vec3& translation, Quat& rotation, Vec3& scale);

bool ApproxEqual(const Mat4& a, const Mat4& b, f32 eps = 1e-5f);

static_assert(sizeof(Mat4) == 64, "Mat4 must be 16 tightly packed floats");

} // namespace aether
