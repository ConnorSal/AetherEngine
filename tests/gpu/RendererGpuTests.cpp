// End-to-end renderer tests on the WARP software rasterizer: they create a real D3D12 device, render
// offscreen and read the pixels back. They run on machines without a GPU (CI) and are labelled 'gpu'.
#include <aether/render/Renderer.h>
#include <aether/rhi/Device.h>

#include <doctest/doctest.h>

#include <vector>

using namespace aether;
using namespace aether::render;

namespace
{

constexpr u32 kSize = 64;

struct Pixel
{
    u8 r, g, b, a;
};

Pixel At(const std::vector<u8>& rgba, u32 x, u32 y)
{
    const usize i = (static_cast<usize>(y) * kSize + x) * 4u;
    return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
}

RendererDesc OffscreenDesc()
{
    RendererDesc desc;
    desc.useWarp = true;
    desc.enableDebugLayer = true;
    desc.offscreenWidth = kSize;
    desc.offscreenHeight = kSize;
    desc.clearColor = {0.0f, 0.0f, 0.3f};
    return desc;
}

} // namespace

TEST_SUITE("gpu")
{
    TEST_CASE("WARP device starts and reports itself")
    {
        rhi::DeviceDesc desc;
        desc.useWarp = true;
        desc.enableDebugLayer = true;
        const auto device = rhi::CreateDevice(desc);
        REQUIRE_MESSAGE(device != nullptr, "D3D12 WARP device could not be created");
        CHECK(device->GetInfo().isSoftware);
        CHECK_FALSE(device->GetInfo().adapterName.empty());

        // An empty frame round-trips through the queue.
        device->BeginFrame();
        device->EndFrame(nullptr);
        device->WaitIdle();
        CHECK(device->GetFrameNumber() == 1);
        CHECK(device->GetDebugErrorCount() == 0);
    }

    TEST_CASE("Clear colour reaches the output through the tonemapper")
    {
        Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        renderer.RenderFrame();
        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));

        // Linear 0.3 blue -> PBR Neutral leaves it alone -> sRGB 0.584 -> 149.
        const Pixel p = At(pixels, kSize / 2, kSize / 2);
        CHECK(p.r < 4);
        CHECK(p.g < 4);
        CHECK(p.b == doctest::Approx(149).epsilon(0.03));
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }

    TEST_CASE("A lit mesh is drawn, and back faces are culled")
    {
        Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        const MeshHandle plane = renderer.CreateMesh(MakePlane(4.0f), "Plane");
        REQUIRE(plane.IsValid());

        DirectionalLight light;
        light.direction = {0.0f, -1.0f, 0.0f};
        light.intensity = 2.0f;
        renderer.SetLight(light);
        renderer.SetAmbient({0.1f, 0.1f, 0.1f});
        const Material red{{1.0f, 0.0f, 0.0f, 1.0f}, 0.0f, 1.0f, {}};

        // Seen from above, the plane's front faces the camera and fills the centre.
        renderer.SetCamera(Camera::LookAt({0.0f, 3.0f, 1.0f}, Vec3::Zero(), math::ToRadians(60.0f), 1.0f));
        renderer.DrawMesh(plane, Mat4::Identity(), red);
        renderer.RenderFrame();
        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));
        const Pixel lit = At(pixels, kSize / 2, kSize / 2);
        CHECK(lit.r > 100);
        CHECK(lit.g < 30);
        CHECK(lit.b < 30);
        CHECK(renderer.GetStats().meshDraws == 1);

        // From below we see its back, which is culled: only the clear colour remains.
        renderer.SetCamera(Camera::LookAt({0.0f, -3.0f, 1.0f}, Vec3::Zero(), math::ToRadians(60.0f), 1.0f));
        renderer.DrawMesh(plane, Mat4::Identity(), red);
        renderer.RenderFrame();
        REQUIRE(renderer.ReadbackOutput(pixels));
        const Pixel culled = At(pixels, kSize / 2, kSize / 2);
        CHECK(culled.r < 4);
        CHECK(culled.b > 120);
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }

    TEST_CASE("Sprites are drawn in pixel space over the 3D scene")
    {
        Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));

        // A 16x16 green sprite centred at (16, 48): the upper-left quadrant, because +Y is up.
        Sprite sprite;
        sprite.position = {16.0f, 48.0f};
        sprite.size = {16.0f, 16.0f};
        sprite.color = {0.0f, 1.0f, 0.0f, 1.0f};
        renderer.DrawSprite(sprite);
        renderer.RenderFrame();
        CHECK(renderer.GetStats().sprites == 1);

        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));
        // Rows come back top row first, so y = 48 up from the bottom is row 64 - 48 = 16.
        const Pixel inside = At(pixels, 16, 16);
        CHECK(inside.g > 200);
        CHECK(inside.r < 60);
        CHECK(inside.b < 60);
        const Pixel outside = At(pixels, 48, 48);
        CHECK(outside.g < 4);
        CHECK(outside.b > 120);
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }

    TEST_CASE("Transient textures are reused from frame to frame")
    {
        Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        renderer.RenderFrame();
        const u32 afterFirst = renderer.GetStats().transientTextures;
        for (int i = 0; i < 5; ++i)
        {
            renderer.RenderFrame();
        }
        CHECK(afterFirst == 2); // scene colour and depth
        CHECK(renderer.GetStats().transientTextures == afterFirst);
        CHECK(renderer.GetStats().passesExecuted == 2); // no sprites: Scene and Tonemap
    }
}
