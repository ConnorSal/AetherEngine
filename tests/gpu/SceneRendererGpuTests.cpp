// A scene saved as text, loaded back and drawn through the SceneRenderer on WARP.
#include <aether/math/Math.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scenerender/SceneRenderer.h>

#include <doctest/doctest.h>

#include <vector>

using namespace aether;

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

render::RendererDesc OffscreenDesc()
{
    render::RendererDesc desc;
    desc.useWarp = true;
    desc.enableDebugLayer = true;
    desc.offscreenWidth = kSize;
    desc.offscreenHeight = kSize;
    return desc;
}

} // namespace

TEST_SUITE("gpu")
{
    TEST_CASE("A scene loaded from text renders its camera, light, mesh and sprite")
    {
        // Built in code, saved, loaded into another scene: only the loaded copy is drawn.
        Scene built;
        const Entity cameraEntity = built.CreateEntity("Camera");
        built.GetTransform(cameraEntity).position = {0.0f, 3.0f, 0.0f};
        built.GetTransform(cameraEntity).rotation = Quat::FromAxisAngle({1.0f, 0.0f, 0.0f}, -math::kHalfPi);
        Camera& camera = built.Add<Camera>(cameraEntity);
        camera.clearColor = {0.0f, 0.0f, 0.3f};

        const Entity sun = built.CreateEntity("Sun");
        built.GetTransform(sun).rotation =
            Quat::FromAxisAngle({1.0f, 0.0f, 0.0f}, -math::kHalfPi); // straight down
        built.Add<Light>(sun).intensity = 2.0f;

        // A red ground plane under a parent that is moved, so the hierarchy is part of the picture.
        const Entity parent = built.CreateEntity("Parent");
        built.GetTransform(parent).position = {0.0f, -1.0f, 0.0f};
        const Entity ground = built.CreateEntity("Ground", parent);
        built.GetTransform(ground).scale = Vec3(4.0f);
        MeshRenderer& mesh = built.Add<MeshRenderer>(ground);
        mesh.mesh = AssetRef(builtin::kPlane);
        mesh.baseColor = {1.0f, 0.0f, 0.0f, 1.0f};
        mesh.roughness = 1.0f;

        const Entity spriteEntity = built.CreateEntity("Sprite");
        built.GetTransform(spriteEntity).position = {16.0f, 48.0f, 0.0f};
        SpriteRenderer& sprite = built.Add<SpriteRenderer>(spriteEntity);
        sprite.size = {16.0f, 16.0f};
        sprite.color = {0.0f, 1.0f, 0.0f, 1.0f};

        const Entity missing = built.CreateEntity("Missing mesh");
        built.Add<MeshRenderer>(missing).mesh = AssetRef(AssetGuid{0x1234, 0x5678});

        Scene scene;
        const SceneLoadResult result = LoadSceneFromText(scene, SaveSceneToText(built));
        REQUIRE_MESSAGE(result.success, result.error);

        render::Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        SceneRenderer sceneRenderer(renderer);
        sceneRenderer.RegisterBuiltinMeshes();
        sceneRenderer.Submit(scene);
        renderer.RenderFrame();

        CHECK(sceneRenderer.GetStats().hasCamera);
        CHECK(sceneRenderer.GetStats().hasLight);
        CHECK(sceneRenderer.GetStats().meshes == 1); // the unregistered mesh is skipped
        CHECK(sceneRenderer.GetStats().sprites == 1);

        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));
        const Pixel groundPixel = At(pixels, 40, 40);
        CHECK(groundPixel.r > 100);
        CHECK(groundPixel.g < 30);
        const Pixel spritePixel = At(pixels, 16, 16); // y = 48 from the bottom is row 16
        CHECK(spritePixel.g > 200);
        CHECK(spritePixel.r < 60);
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }
}
