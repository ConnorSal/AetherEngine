#pragma once

#include <aether/render/Renderer.h>

#include <imgui.h>

namespace aether::editor
{

// Dear ImGui's renderer backend on top of the engine's RHI: the font atlas and other ImGui textures become
// RHI textures, draw lists are copied into the per-frame upload ring and drawn by ImGui.hlsl in the
// renderer's overlay pass (straight into the back buffer, after the scene).
//
// Textures are named in ImGui by ToTextureId(bindless index), so any engine texture can be shown with
// ImGui::Image (the Scene view shows its render target that way).
class ImGuiRenderer final : public render::IRenderOverlay
{
public:
    ImGuiRenderer() = default;
    ~ImGuiRenderer() override;
    ImGuiRenderer(const ImGuiRenderer&) = delete;
    ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

    // Call with the ImGui context current. Loads ImGui.vs/ps.cso from `shaderDirectory` (empty: the
    // renderer's default folder).
    bool Initialize(render::Renderer& renderer, const fs::Path& shaderDirectory = {});
    void Shutdown();

    // Call after ImGui::Render() and before Renderer::RenderFrame(): uploads new or changed ImGui textures
    // (the font atlas) and keeps the draw data for the overlay pass.
    void Prepare(ImDrawData* drawData);

    void RecordOverlay(render::RenderPassContext& context, u32 outputWidth, u32 outputHeight) override;

    static ImTextureID ToTextureId(rhi::BindlessIndex index) { return static_cast<ImTextureID>(index) + 1; }
    static rhi::BindlessIndex FromTextureId(ImTextureID id)
    {
        return static_cast<rhi::BindlessIndex>(id - 1);
    }

    u32 GetLastDrawCount() const { return m_lastDrawCount; }

private:
    void UpdateTexture(ImTextureData& texture);
    void DestroyTexture(ImTextureData& texture);
    void SetupRenderState(rhi::ICommandList& cmd) const;

    render::Renderer* m_renderer = nullptr;
    rhi::PipelineHandle m_pipeline;
    ImDrawData* m_drawData = nullptr;
    u32 m_lastDrawCount = 0;
};

} // namespace aether::editor
