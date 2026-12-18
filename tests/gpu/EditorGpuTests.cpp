// The editor's Dear ImGui renderer and its Scene view on the WARP software rasterizer: ImGui draw lists go
// through ImGui.hlsl into the overlay pass, and the Scene view renders the scene into its own target.
#include <aether/render/Renderer.h>
#include <aether/rhi/Device.h>
#include <aether/scene/Components.h>
#include <aether/scenerender/SceneRenderer.h>

#include <doctest/doctest.h>
#include <Editor.h>
#include <imgui.h>
#include <ImGuiRenderer.h>

#include <ostream> // doctest prints std::string_view operands through operator<<
#include <vector>

using namespace aether;
using namespace aether::editor;

namespace
{

constexpr u32 kWidth = 320;
constexpr u32 kHeight = 200;

struct Pixel
{
    u8 r, g, b, a;
};

Pixel At(const std::vector<u8>& rgba, u32 x, u32 y)
{
    const usize i = (static_cast<usize>(y) * kWidth + x) * 4u;
    return {rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]};
}

render::RendererDesc OffscreenDesc()
{
    render::RendererDesc desc;
    desc.useWarp = true;
    desc.enableDebugLayer = true;
    desc.offscreenWidth = kWidth;
    desc.offscreenHeight = kHeight;
    desc.clearColor = {0.0f, 0.0f, 0.0f};
    return desc;
}

// A Dear ImGui context drawn by ImGuiRenderer into an offscreen renderer.
class ImGuiGpuContext
{
public:
    explicit ImGuiGpuContext(render::Renderer& renderer)
        : m_renderer(renderer)
    {
        m_context = ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.DisplaySize = {static_cast<f32>(kWidth), static_cast<f32>(kHeight)};
        io.DeltaTime = 1.0f / 60.0f;
        initialized = m_imguiRenderer.Initialize(renderer);
        renderer.SetOverlay(&m_imguiRenderer);
    }
    ~ImGuiGpuContext()
    {
        m_renderer.SetOverlay(nullptr);
        m_imguiRenderer.Shutdown();
        ImGui::DestroyContext(m_context);
    }
    ImGuiGpuContext(const ImGuiGpuContext&) = delete;
    ImGuiGpuContext& operator=(const ImGuiGpuContext&) = delete;

    void EndFrame()
    {
        ImGui::Render();
        m_imguiRenderer.Prepare(ImGui::GetDrawData());
    }

    bool initialized = false;
    ImGuiRenderer& GetImGuiRenderer() { return m_imguiRenderer; }

private:
    render::Renderer& m_renderer;
    ImGuiContext* m_context = nullptr;
    ImGuiRenderer m_imguiRenderer;
};

} // namespace

TEST_SUITE("gpu")
{
    TEST_CASE("ImGui draws rectangles and text into the output")
    {
        render::Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        ImGuiGpuContext imgui(renderer);
        REQUIRE(imgui.initialized);

        for (int frame = 0; frame < 2; ++frame)
        {
            ImGui::NewFrame();
            ImDrawList* drawList = ImGui::GetForegroundDrawList();
            // Opaque red on the left, half-transparent white on the right (blended over black).
            drawList->AddRectFilled({10.0f, 10.0f}, {60.0f, 60.0f}, IM_COL32(255, 0, 0, 255));
            drawList->AddRectFilled({100.0f, 10.0f}, {150.0f, 60.0f}, IM_COL32(255, 255, 255, 128));
            // Clipped away: only the part inside the clip rectangle is drawn.
            drawList->PushClipRect({200.0f, 10.0f}, {220.0f, 60.0f});
            drawList->AddRectFilled({180.0f, 10.0f}, {260.0f, 60.0f}, IM_COL32(0, 255, 0, 255));
            drawList->PopClipRect();
            drawList->AddText({10.0f, 120.0f}, IM_COL32(255, 255, 255, 255), "Hello AetherEditor");
            imgui.EndFrame();
            renderer.RenderFrame();
        }

        std::vector<u8> pixels;
        REQUIRE(renderer.ReadbackOutput(pixels));
        const Pixel red = At(pixels, 35, 35);
        CHECK(red.r == 255);
        CHECK(red.g == 0);
        CHECK(red.b == 0);
        const Pixel white = At(pixels, 125, 35);
        CHECK(white.r == doctest::Approx(128).epsilon(0.03));
        CHECK(white.g == doctest::Approx(128).epsilon(0.03));
        const Pixel background = At(pixels, 80, 35);
        CHECK(background.r < 4);
        CHECK(background.g < 4);
        CHECK(At(pixels, 210, 35).g == 255); // inside the clip rectangle
        CHECK(At(pixels, 190, 35).g < 4);    // clipped
        CHECK(At(pixels, 240, 35).g < 4);    // clipped

        // The text: some pixels of the line are lit (the font atlas was uploaded and sampled).
        u32 lit = 0;
        for (u32 y = 118; y < 145; ++y)
        {
            for (u32 x = 10; x < 160; ++x)
            {
                lit += At(pixels, x, y).r > 128 ? 1u : 0u;
            }
        }
        CHECK(lit > 50);
        CHECK(imgui.GetImGuiRenderer().GetLastDrawCount() > 0);
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }

    TEST_CASE("The editor renders its panels and the Scene view")
    {
        RegisterSceneTypes();
        render::Renderer renderer;
        REQUIRE(renderer.Initialize(nullptr, OffscreenDesc()));
        SceneRenderer sceneRenderer(renderer);
        sceneRenderer.RegisterBuiltinMeshes();
        ImGuiGpuContext imgui(renderer);
        REQUIRE(imgui.initialized);
        ImGui::GetIO().DisplaySize = {static_cast<f32>(kWidth), static_cast<f32>(kHeight)};

        {
            EditorServices services;
            services.renderer = &renderer;
            services.sceneRenderer = &sceneRenderer;
            Editor editor(std::move(services));
            for (int frame = 0; frame < 4; ++frame)
            {
                ImGui::NewFrame();
                editor.DrawUi(1.0 / 60.0);
                imgui.EndFrame();
                editor.SubmitScene();
                renderer.RenderFrame();
            }
            std::vector<u8> pixels;
            REQUIRE(renderer.ReadbackOutput(pixels));
            CHECK(renderer.GetViewTarget()); // the Scene view's render target is in use
            CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
        }
        // Closing the editor gives the Scene view's target back.
        CHECK_FALSE(renderer.GetViewTarget());
        renderer.RenderFrame();
        CHECK(renderer.GetDevice().GetDebugErrorCount() == 0);
    }
}
