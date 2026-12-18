// Milestone 2 sample: the DX12 renderer drawing lit 3D meshes and 2D sprites through one render graph.
//
//   HelloRender.exe [--warp] [--d3d-debug] [--gpu-validation] [--no-vsync] [--max-frames N]
#include <aether/math/Math.h>
#include <aether/render/Renderer.h>
#include <aether/runtime/Application.h>
#include <aether/runtime/RendererCommandLine.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <vector>

namespace
{

using namespace aether;

constexpr std::string_view kLog = "HelloRender";

// A soft white ring with transparent surroundings, generated here because image loading arrives in M6.
std::vector<u8> MakeRingTexture(u32 size)
{
    std::vector<u8> pixels(static_cast<usize>(size) * size * 4u);
    const f32 center = 0.5f * static_cast<f32>(size - 1);
    for (u32 y = 0; y < size; ++y)
    {
        for (u32 x = 0; x < size; ++x)
        {
            const f32 dx = (static_cast<f32>(x) - center) / center;
            const f32 dy = (static_cast<f32>(y) - center) / center;
            const f32 distance = std::sqrt(dx * dx + dy * dy);
            const f32 ring = 1.0f - math::Clamp(std::fabs(distance - 0.7f) / 0.25f, 0.0f, 1.0f);
            const f32 core = 1.0f - math::Clamp(distance / 0.3f, 0.0f, 1.0f);
            const f32 alpha = math::Clamp(ring + core, 0.0f, 1.0f);
            u8* p = &pixels[(static_cast<usize>(y) * size + x) * 4u];
            p[0] = 255;
            p[1] = 255;
            p[2] = 255;
            p[3] = static_cast<u8>(alpha * 255.0f);
        }
    }
    return pixels;
}

std::vector<u8> MakeCheckerTexture(u32 size, u32 cells)
{
    std::vector<u8> pixels(static_cast<usize>(size) * size * 4u);
    const u32 cell = size / cells;
    for (u32 y = 0; y < size; ++y)
    {
        for (u32 x = 0; x < size; ++x)
        {
            const bool light = ((x / cell) + (y / cell)) % 2 == 0;
            u8* p = &pixels[(static_cast<usize>(y) * size + x) * 4u];
            p[0] = light ? 240 : 40;
            p[1] = light ? 240 : 90;
            p[2] = light ? 240 : 200;
            p[3] = 255;
        }
    }
    return pixels;
}

class HelloRenderApp final : public Application
{
public:
    HelloRenderApp(ApplicationDesc desc, render::RendererDesc rendererDesc)
        : Application(std::move(desc))
        , m_rendererDesc(std::move(rendererDesc))
    {
    }

protected:
    bool OnInit() override
    {
        if (!m_renderer.Initialize(&GetWindow(), m_rendererDesc))
        {
            AE_LOG_ERROR(kLog, "Could not start the renderer (see the messages above)");
            return false;
        }

        m_cube = m_renderer.CreateMesh(render::MakeCube(1.0f), "Cube");
        m_sphere = m_renderer.CreateMesh(render::MakeSphere(0.5f, 48, 24), "Sphere");
        m_ground = m_renderer.CreateMesh(render::MakePlane(1.0f), "Ground");

        const std::vector<u8> ring = MakeRingTexture(128);
        m_ringTexture = m_renderer.CreateTexture(128, 128, ring, "Ring");
        const std::vector<u8> checker = MakeCheckerTexture(64, 8);
        m_checkerTexture = m_renderer.CreateTexture(64, 64, checker, "Checker");
        if (!m_cube || !m_sphere || !m_ground || !m_ringTexture || !m_checkerTexture)
        {
            return false;
        }

        render::DirectionalLight light;
        light.direction = {-0.5f, -1.0f, -0.4f};
        light.color = {1.0f, 0.96f, 0.9f};
        light.intensity = 3.5f;
        m_renderer.SetLight(light);
        m_renderer.SetAmbient({0.10f, 0.12f, 0.16f});
        UpdateCamera();

        AE_LOG_INFO(kLog, "A lit cube and sphere in 3D, and two sprites in 2D, all in one render graph. "
                          "Close the window to exit");
        return true;
    }

    void OnShutdown() override { m_renderer.Shutdown(); }

    void OnFixedUpdate(f64 fixedDt) override
    {
        const f32 dt = static_cast<f32>(fixedDt);
        m_angle += math::ToRadians(45.0f) * dt;

        // Bounce the ring sprite around the window.
        const f32 width = static_cast<f32>(m_renderer.GetOutputWidth());
        const f32 height = static_cast<f32>(m_renderer.GetOutputHeight());
        const f32 half = 0.5f * kRingSize;
        m_ringPosition += m_ringVelocity * dt;
        if (m_ringPosition.x < half || m_ringPosition.x > width - half)
        {
            m_ringVelocity.x = -m_ringVelocity.x;
            m_ringPosition.x = math::Clamp(m_ringPosition.x, half, std::max(width - half, half));
        }
        if (m_ringPosition.y < half || m_ringPosition.y > height - half)
        {
            m_ringVelocity.y = -m_ringVelocity.y;
            m_ringPosition.y = math::Clamp(m_ringPosition.y, half, std::max(height - half, half));
        }
    }

    void OnUpdate(f64 dt) override
    {
        m_titleTimer += dt;
        ++m_framesSinceTitle;
        if (m_titleTimer >= 0.5)
        {
            const f64 fps = static_cast<f64>(m_framesSinceTitle) / m_titleTimer;
            GetWindow().SetTitle(std::format("AetherEngine - Hello Render - {:.0f} FPS", fps));
            m_titleTimer = 0.0;
            m_framesSinceTitle = 0;
        }
    }

    void OnRender() override
    {
        // 3D: a spinning cube, a gold sphere and a ground plane, lit by one directional light.
        const Quat spin = Quat::FromAxisAngle(Normalize(Vec3{0.3f, 1.0f, 0.2f}), m_angle);
        m_renderer.DrawMesh(m_cube, Mat4::TRS({-0.9f, 0.6f, 0.0f}, spin, Vec3::One()),
                            {{0.9f, 0.35f, 0.1f, 1.0f}, 0.0f, 0.45f, {}});
        m_renderer.DrawMesh(m_sphere, Mat4::TRS({0.9f, 0.6f, 0.0f}, Quat::Identity(), Vec3(1.2f)),
                            {{1.0f, 0.78f, 0.34f, 1.0f}, 1.0f, 0.3f, {}});
        m_renderer.DrawMesh(m_ground, Mat4::TRS({0.0f, -0.1f, 0.0f}, Quat::Identity(), Vec3(6.0f)),
                            {{0.5f, 0.5f, 0.52f, 1.0f}, 0.0f, 0.8f, m_checkerTexture});

        // 2D: a bouncing ring and a spinning checker card in the top-right corner (pixel coordinates,
        // origin bottom-left).
        render::Sprite ring;
        ring.position = m_ringPosition;
        ring.size = {kRingSize, kRingSize};
        ring.color = {0.3f, 0.8f, 1.0f, 1.0f};
        ring.texture = m_ringTexture;
        ring.layer = 1;
        m_renderer.DrawSprite(ring);

        render::Sprite card;
        card.position = {static_cast<f32>(m_renderer.GetOutputWidth()) - 110.0f,
                         static_cast<f32>(m_renderer.GetOutputHeight()) - 110.0f};
        card.size = {128.0f, 128.0f};
        card.rotation = -m_angle;
        card.texture = m_checkerTexture;
        m_renderer.DrawSprite(card);

        m_renderer.RenderFrame();
    }

    void OnEvent(const Event& event) override
    {
        if (event.type == EventType::WindowPixelSizeChanged)
        {
            m_renderer.Resize(event.width, event.height);
            UpdateCamera();
        }
    }

private:
    static constexpr f32 kRingSize = 96.0f;

    void UpdateCamera()
    {
        const f32 aspect = static_cast<f32>(m_renderer.GetOutputWidth()) /
                           static_cast<f32>(std::max(m_renderer.GetOutputHeight(), 1u));
        m_renderer.SetCamera(
            render::Camera::LookAt({0.0f, 1.6f, 3.6f}, {0.0f, 0.4f, 0.0f}, math::ToRadians(55.0f), aspect));
    }

    render::RendererDesc m_rendererDesc;
    render::Renderer m_renderer;
    render::MeshHandle m_cube;
    render::MeshHandle m_sphere;
    render::MeshHandle m_ground;
    rhi::TextureHandle m_ringTexture;
    rhi::TextureHandle m_checkerTexture;

    f32 m_angle = 0.0f;
    Vec2 m_ringPosition = {200.0f, 200.0f};
    Vec2 m_ringVelocity = {260.0f, 190.0f};
    f64 m_titleTimer = 0.0;
    u32 m_framesSinceTitle = 0;
};

} // namespace

int main(int argc, char** argv)
{
    const CommandLine commandLine(argc, argv);

    ApplicationDesc desc;
    desc.name = "HelloRender";
    desc.window.title = "AetherEngine - Hello Render";
    desc.maxFps = 0; // presentation with vsync paces the loop
    ApplyCommandLine(desc, commandLine);

    render::RendererDesc rendererDesc;
    ApplyCommandLine(rendererDesc, commandLine);

    HelloRenderApp app(std::move(desc), std::move(rendererDesc));
    return app.Run();
}
