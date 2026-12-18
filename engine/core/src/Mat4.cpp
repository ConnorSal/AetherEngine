#include <aether/math/Mat4.h>

#include <cmath>

namespace aether
{

Mat4 Mat4::Translation(Vec3 t)
{
    Mat4 m;
    m.columns[3] = {t.x, t.y, t.z, 1.0f};
    return m;
}

Mat4 Mat4::Scale(Vec3 s)
{
    Mat4 m;
    m.columns[0].x = s.x;
    m.columns[1].y = s.y;
    m.columns[2].z = s.z;
    return m;
}

Mat4 Mat4::Rotation(Quat q)
{
    const f32 xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const f32 xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const f32 wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    Mat4 m;
    m.columns[0] = {1.0f - 2.0f * (yy + zz), 2.0f * (xy + wz), 2.0f * (xz - wy), 0.0f};
    m.columns[1] = {2.0f * (xy - wz), 1.0f - 2.0f * (xx + zz), 2.0f * (yz + wx), 0.0f};
    m.columns[2] = {2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - 2.0f * (xx + yy), 0.0f};
    return m;
}

Mat4 Mat4::TRS(Vec3 translation, Quat rotation, Vec3 scale)
{
    Mat4 m = Rotation(rotation);
    m.columns[0] *= scale.x;
    m.columns[1] *= scale.y;
    m.columns[2] *= scale.z;
    m.columns[3] = {translation.x, translation.y, translation.z, 1.0f};
    return m;
}

Mat4 Mat4::LookAt(Vec3 eye, Vec3 target, Vec3 up)
{
    const Vec3 f = Normalize(target - eye);
    const Vec3 s = Normalize(Cross(f, up));
    const Vec3 u = Cross(s, f);

    Mat4 m;
    m.columns[0] = {s.x, u.x, -f.x, 0.0f};
    m.columns[1] = {s.y, u.y, -f.y, 0.0f};
    m.columns[2] = {s.z, u.z, -f.z, 0.0f};
    m.columns[3] = {-Dot(s, eye), -Dot(u, eye), Dot(f, eye), 1.0f};
    return m;
}

Mat4 Mat4::Perspective(f32 verticalFovRadians, f32 aspect, f32 nearZ, f32 farZ)
{
    const f32 f = 1.0f / std::tan(0.5f * verticalFovRadians);
    Mat4 m;
    m.columns[0] = {f / aspect, 0.0f, 0.0f, 0.0f};
    m.columns[1] = {0.0f, f, 0.0f, 0.0f};
    m.columns[2] = {0.0f, 0.0f, farZ / (nearZ - farZ), -1.0f};
    m.columns[3] = {0.0f, 0.0f, -(farZ * nearZ) / (farZ - nearZ), 0.0f};
    return m;
}

Mat4 Mat4::Orthographic(f32 left, f32 right, f32 bottom, f32 top, f32 nearZ, f32 farZ)
{
    Mat4 m;
    m.columns[0] = {2.0f / (right - left), 0.0f, 0.0f, 0.0f};
    m.columns[1] = {0.0f, 2.0f / (top - bottom), 0.0f, 0.0f};
    m.columns[2] = {0.0f, 0.0f, -1.0f / (farZ - nearZ), 0.0f};
    m.columns[3] = {-(right + left) / (right - left), -(top + bottom) / (top - bottom),
                    -nearZ / (farZ - nearZ), 1.0f};
    return m;
}

Vec4 operator*(const Mat4& m, Vec4 v)
{
    return m.columns[0] * v.x + m.columns[1] * v.y + m.columns[2] * v.z + m.columns[3] * v.w;
}

Mat4 operator*(const Mat4& a, const Mat4& b)
{
    return {a * b.columns[0], a * b.columns[1], a * b.columns[2], a * b.columns[3]};
}

Mat4 Transpose(const Mat4& m)
{
    Mat4 t;
    for (usize c = 0; c < 4; ++c)
    {
        for (usize r = 0; r < 4; ++r)
        {
            t.columns[c][r] = m.columns[r][c];
        }
    }
    return t;
}

Mat4 Inverse(const Mat4& matrix)
{
    // Cofactor expansion. Works on the flat array regardless of storage order because
    // inverse(transpose(M)) == transpose(inverse(M)).
    const f32* m = matrix.Data();
    f32 inv[16];

    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    const f32 det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-12f)
    {
        return Mat4::Identity();
    }

    const f32 invDet = 1.0f / det;
    Mat4 result;
    for (usize c = 0; c < 4; ++c)
    {
        result.columns[c] = {inv[c * 4 + 0] * invDet, inv[c * 4 + 1] * invDet, inv[c * 4 + 2] * invDet,
                             inv[c * 4 + 3] * invDet};
    }
    return result;
}

Vec3 TransformPoint(const Mat4& m, Vec3 p)
{
    const Vec4 r = m * Vec4{p, 1.0f};
    return std::fabs(r.w) > math::kEpsilon ? r.XYZ() / r.w : r.XYZ();
}

Vec3 TransformDirection(const Mat4& m, Vec3 d)
{
    return (m * Vec4{d, 0.0f}).XYZ();
}

void Decompose(const Mat4& m, Vec3& translation, Quat& rotation, Vec3& scale)
{
    translation = m.columns[3].XYZ();

    Vec3 c0 = m.columns[0].XYZ();
    Vec3 c1 = m.columns[1].XYZ();
    Vec3 c2 = m.columns[2].XYZ();
    scale = {Length(c0), Length(c1), Length(c2)};
    if (Dot(Cross(c0, c1), c2) < 0.0f)
    {
        scale.x = -scale.x; // mirrored: fold the reflection into X
    }

    c0 = scale.x != 0.0f ? c0 / scale.x : Vec3::Right();
    c1 = scale.y != 0.0f ? c1 / scale.y : Vec3::Up();
    c2 = scale.z != 0.0f ? c2 / scale.z : Vec3{0.0f, 0.0f, 1.0f};

    // Rotation matrix to quaternion (Shepperd's method). r_rc = row r, column c.
    const f32 r00 = c0.x, r10 = c0.y, r20 = c0.z;
    const f32 r01 = c1.x, r11 = c1.y, r21 = c1.z;
    const f32 r02 = c2.x, r12 = c2.y, r22 = c2.z;
    const f32 trace = r00 + r11 + r22;

    Quat q;
    if (trace > 0.0f)
    {
        const f32 s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, 0.25f * s};
    }
    else if (r00 > r11 && r00 > r22)
    {
        const f32 s = std::sqrt(1.0f + r00 - r11 - r22) * 2.0f;
        q = {0.25f * s, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s};
    }
    else if (r11 > r22)
    {
        const f32 s = std::sqrt(1.0f + r11 - r00 - r22) * 2.0f;
        q = {(r01 + r10) / s, 0.25f * s, (r12 + r21) / s, (r02 - r20) / s};
    }
    else
    {
        const f32 s = std::sqrt(1.0f + r22 - r00 - r11) * 2.0f;
        q = {(r02 + r20) / s, (r12 + r21) / s, 0.25f * s, (r10 - r01) / s};
    }
    rotation = Normalize(q);
}

bool ApproxEqual(const Mat4& a, const Mat4& b, f32 eps)
{
    for (usize c = 0; c < 4; ++c)
    {
        if (!ApproxEqual(a.columns[c], b.columns[c], eps))
        {
            return false;
        }
    }
    return true;
}

} // namespace aether
