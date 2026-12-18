#include <aether/math/Math.h>

#include <doctest/doctest.h>

using namespace aether;

TEST_SUITE("Math")
{
    TEST_CASE("Vec3 arithmetic, dot and cross")
    {
        constexpr Vec3 a{1, 2, 3};
        constexpr Vec3 b{4, 5, 6};
        static_assert(a + b == Vec3{5, 7, 9});
        static_assert(Dot(a, b) == 32.0f);
        static_assert(Cross(Vec3::Right(), Vec3::Up()) == Vec3{0, 0, 1}); // right-handed

        CHECK(Length(Vec3{3, 4, 0}) == doctest::Approx(5.0f));
        CHECK(ApproxEqual(Normalize(Vec3{0, 0, 5}), Vec3{0, 0, 1}));
        CHECK(Normalize(Vec3{}) == Vec3{}); // degenerate input stays finite
        CHECK(ApproxEqual(Lerp(Vec3{0, 0, 0}, Vec3{10, 20, 30}, 0.5f), Vec3{5, 10, 15}));
    }

    TEST_CASE("Angle conversion and approx compare")
    {
        CHECK(math::ToRadians(180.0f) == doctest::Approx(math::kPi));
        CHECK(math::ToDegrees(math::kHalfPi) == doctest::Approx(90.0f));
        CHECK(math::ApproxEqual(1000.0f, 1000.001f));
        CHECK_FALSE(math::ApproxEqual(1.0f, 1.1f));
    }

    TEST_CASE("Quat rotates counter-clockwise about its axis")
    {
        const Quat q = Quat::FromAxisAngle(Vec3::Up(), math::ToRadians(90.0f));
        // Looking down from +Y, -Z (forward) turns to -X (left).
        CHECK(ApproxEqual(q * Vec3::Forward(), Vec3{-1, 0, 0}));
        CHECK(ApproxEqual(q * Vec3::Right(), Vec3{0, 0, -1}));

        const Quat inverse = Inverse(q);
        CHECK(ApproxEqual(inverse * (q * Vec3{1, 2, 3}), Vec3{1, 2, 3}));
        CHECK(ApproxEqual(q * Quat::Identity(), q));
    }

    TEST_CASE("Quat Euler round trip")
    {
        const Vec3 angles{math::ToRadians(30.0f), math::ToRadians(-60.0f), math::ToRadians(15.0f)};
        const Quat q = Quat::FromEuler(angles);
        CHECK(ApproxEqual(q.ToEuler(), angles, 1e-4f));

        // Composition order: roll, then pitch, then yaw.
        const Quat expected = Quat::FromAxisAngle(Vec3::Up(), angles.y) *
                              Quat::FromAxisAngle(Vec3::Right(), angles.x) *
                              Quat::FromAxisAngle({0, 0, 1}, angles.z);
        CHECK(ApproxEqual(q, expected));
    }

    TEST_CASE("Quat Slerp")
    {
        const Quat a = Quat::Identity();
        const Quat b = Quat::FromAxisAngle(Vec3::Up(), math::ToRadians(90.0f));
        CHECK(ApproxEqual(Slerp(a, b, 0.0f), a));
        CHECK(ApproxEqual(Slerp(a, b, 1.0f), b));
        CHECK(ApproxEqual(Slerp(a, b, 0.5f), Quat::FromAxisAngle(Vec3::Up(), math::ToRadians(45.0f))));
        // Takes the short way even when b is given with the opposite sign.
        const Quat negB{-b.x, -b.y, -b.z, -b.w};
        CHECK(ApproxEqual(Slerp(a, negB, 0.5f), Quat::FromAxisAngle(Vec3::Up(), math::ToRadians(45.0f))));
    }

    TEST_CASE("Mat4 is column-major and acts on column vectors")
    {
        const Mat4 t = Mat4::Translation({1, 2, 3});
        CHECK(t.At(0, 3) == 1.0f);   // row 0, column 3
        CHECK(t.Data()[12] == 1.0f); // translation lives in the last 4 floats
        CHECK(ApproxEqual(TransformPoint(t, {0, 0, 0}), Vec3{1, 2, 3}));
        CHECK(ApproxEqual(TransformDirection(t, {1, 0, 0}), Vec3{1, 0, 0})); // directions ignore translation
    }

    TEST_CASE("Mat4 TRS order and inverse")
    {
        const Vec3 translation{10, -5, 2};
        const Quat rotation = Quat::FromEuler(0.3f, 1.1f, -0.4f);
        const Vec3 scale{2, 3, 0.5f};
        const Mat4 m = Mat4::TRS(translation, rotation, scale);

        CHECK(ApproxEqual(m, Mat4::Translation(translation) * Mat4::Rotation(rotation) * Mat4::Scale(scale)));

        const Vec3 p{1, 2, 3};
        CHECK(ApproxEqual(TransformPoint(m, p), translation + rotation * (scale * p), 1e-4f));
        CHECK(ApproxEqual(Inverse(m) * m, Mat4::Identity(), 1e-4f));
        CHECK(ApproxEqual(Transpose(Transpose(m)), m));

        Vec3 t2, s2;
        Quat r2;
        Decompose(m, t2, r2, s2);
        CHECK(ApproxEqual(t2, translation, 1e-4f));
        CHECK(ApproxEqual(s2, scale, 1e-4f));
        CHECK(ApproxEqual(r2, rotation, 1e-4f));
    }

    TEST_CASE("Singular matrix inverse falls back to identity")
    {
        CHECK(Inverse(Mat4::Scale({0, 1, 1})) == Mat4::Identity());
    }

    TEST_CASE("LookAt maps the target onto -Z")
    {
        const Mat4 view = Mat4::LookAt({0, 0, 5}, {0, 0, 0}, Vec3::Up());
        CHECK(ApproxEqual(TransformPoint(view, {0, 0, 0}), Vec3{0, 0, -5}));
        CHECK(ApproxEqual(TransformPoint(view, {1, 0, 0}), Vec3{1, 0, -5})); // +X stays to the right
    }

    TEST_CASE("Perspective maps near to depth 0 and far to depth 1")
    {
        const Mat4 proj = Mat4::Perspective(math::ToRadians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f);
        CHECK(TransformPoint(proj, {0, 0, -0.1f}).z == doctest::Approx(0.0f).epsilon(1e-5));
        CHECK(TransformPoint(proj, {0, 0, -100.0f}).z == doctest::Approx(1.0f).epsilon(1e-5));
        const Vec3 mid = TransformPoint(proj, {0, 0, -10.0f});
        CHECK(mid.z > 0.0f);
        CHECK(mid.z < 1.0f);
    }

    TEST_CASE("Orthographic maps the box onto clip space")
    {
        const Mat4 proj = Mat4::Orthographic(-10, 10, -5, 5, 0.0f, 50.0f);
        CHECK(ApproxEqual(TransformPoint(proj, {-10, -5, 0}), Vec3{-1, -1, 0}));
        CHECK(ApproxEqual(TransformPoint(proj, {10, 5, -50}), Vec3{1, 1, 1}));
    }
}
