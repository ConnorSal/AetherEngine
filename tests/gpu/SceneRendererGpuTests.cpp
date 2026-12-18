// A scene saved as text, loaded back and drawn through the SceneRenderer on WARP.
#include "../assets/AssetTestUtils.h"

#include <aether/assets/ImportSettings.h>
#include <aether/editor/AssetTools.h>
#include <aether/math/Math.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scenerender/SceneRenderer.h>

#include <doctest/doctest.h>

#include <ostream>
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

    TEST_CASE("Imported textures, meshes and materials are drawn by GUID and reload when re-imported")
    {
        tests::TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin"});
        assets::AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        database.Update();
        const assets::AssetRecord* checker = database.FindByPath("checker.png");
        const assets::AssetRecord* quad = database.FindByPath("quad.gltf");
        REQUIRE(checker);
        REQUIRE(quad);
        REQUIRE(checker->status == assets::ImportStatus::Imported);
        REQUIRE(quad->status == assets::ImportStatus::Imported);

        // Looking straight down at a large plane with the 8x8 red and blue checker texture.
        Scene scene;
        const Entity cameraEntity = scene.CreateEntity("Camera");
        scene.GetTransform(cameraEntity).position = {0.0f, 3.0f, 0.0f};
        scene.GetTransform(cameraEntity).rotation = Quat::FromAxisAngle({1.0f, 0.0f, 0.0f}, -math::kHalfPi);
        scene.Add<Camera>(cameraEntity).clearColor = {0.0f, 0.0f, 0.0f};
        const Entity sun = scene.CreateEntity("Sun");
        scene.GetTransform(sun).rotation = Quat::FromAxisAngle({1.0f, 0.0f, 0.0f}, -math::kHalfPi);
        scene.Add<Light>(sun).intensity = 3.0f;
        const Entity ground = scene.CreateEntity("Ground");
        scene.GetTransform(ground).scale = Vec3(8.0f);
        MeshRenderer& mesh = scene.Add<MeshRenderer>(ground);
        mesh.mesh = AssetRef(builtin::kPlane);
        mesh.baseColorTexture = AssetRef(checker->guid);
        mesh.roughness = 1.0f;

        // The glTF model, placed above: its mesh and material come from the import.
        assets::ModelData model;
        {
            const std::optional<std::vector<u8>> data = database.LoadArtifact(quad->guid);
            REQUIRE(data.has_value());
            model = assets::DecodeModel(*data).value();
        }
        const Entity placed = editor::InstantiateModel(scene, model, "Quad");
        REQUIRE(placed);
        scene.GetTransform(placed).position = {50.0f, 0.0f, 0.0f}; // out of view: only drawn, not checked

        render::Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        SceneRenderer sceneRenderer(renderer, &database);
        sceneRenderer.RegisterBuiltinMeshes();
        sceneRenderer.Submit(scene);
        renderer.RenderFrame();
        CHECK(sceneRenderer.GetStats().meshes == 2);

        const rhi::TextureHandle texture = sceneRenderer.FindTexture(AssetRef(checker->guid));
        REQUIRE(texture);
        const rhi::TextureDesc* desc = renderer.GetDevice().GetTextureDesc(texture);
        REQUIRE(desc);
        CHECK(desc->width == 8);
        CHECK(desc->mipLevels == 4);
        CHECK(desc->format == rhi::Format::BC7_SRGB);

        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));
        u32 red = 0;
        u32 blue = 0;
        for (u32 y = 4; y < kSize; y += 8)
        {
            for (u32 x = 4; x < kSize; x += 8)
            {
                const Pixel p = At(pixels, x, y);
                red += p.r > 120 && p.b < 60 ? 1u : 0u;
                blue += p.b > 120 && p.r < 60 ? 1u : 0u;
            }
        }
        CHECK(red > 8);
        CHECK(blue > 8);

        // Changing the import settings imports the texture again; the next frame draws the new one.
        const u32 loadsBefore = sceneRenderer.GetLoadCount();
        assets::ReflectedObject settings = database.GetSettings(checker->guid);
        REQUIRE(settings.As<assets::TextureImportSettings>());
        settings.As<assets::TextureImportSettings>()->compression = assets::TextureCompression::Uncompressed;
        settings.As<assets::TextureImportSettings>()->generateMips = false;
        REQUIRE(database.SetSettings(checker->guid, settings));
        REQUIRE(database.WaitForImports());
        database.Update();
        sceneRenderer.Submit(scene);
        renderer.RenderFrame();
        CHECK(sceneRenderer.GetLoadCount() > loadsBefore);
        const rhi::TextureHandle reloaded = sceneRenderer.FindTexture(AssetRef(checker->guid));
        REQUIRE(reloaded);
        const rhi::TextureDesc* reloadedDesc = renderer.GetDevice().GetTextureDesc(reloaded);
        REQUIRE(reloadedDesc);
        CHECK(reloadedDesc->format == rhi::Format::R8G8B8A8_SRGB);
        CHECK(reloadedDesc->mipLevels == 1);
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }
}
