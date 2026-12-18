#include "ImGuiRenderer.h"

#include <aether/core/Log.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace aether::editor
{
namespace
{

constexpr std::string_view kLog = "ImGui";

// Mirrors ImGuiPush in editor/shaders/ImGui.hlsl.
struct ImGuiPush
{
    Vec2 scale;
    Vec2 translate;
    u32 buffer;
    u32 vertexOffset;
    u32 indexOffset;
    u32 texture;
};
static_assert(sizeof(ImGuiPush) == 32);
static_assert(sizeof(ImDrawVert) == 20, "ImGui.hlsl reads 20-byte vertices");
static_assert(sizeof(ImDrawIdx) == 2, "ImGui.hlsl reads 16-bit indices");

std::vector<u8> LoadShader(const fs::Path& directory, std::string_view name)
{
    const fs::Path path = directory / (std::string(name) + ".cso");
    auto bytes = fs::ReadBinary(path);
    if (!bytes || bytes->empty())
    {
        AE_LOG_ERROR(kLog, "Missing shader {}", path.string());
        return {};
    }
    return std::move(*bytes);
}

// Marks "reset the render state" in draw lists; the render loop recognises it and calls nothing.
void ResetRenderStateMarker(const ImDrawList*, const ImDrawCmd*) {}

rhi::TextureHandle HandleOf(const ImTextureData& texture)
{
    return rhi::TextureHandle(static_cast<u32>(reinterpret_cast<uintptr_t>(texture.BackendUserData)));
}

} // namespace

ImGuiRenderer::~ImGuiRenderer()
{
    Shutdown();
}

bool ImGuiRenderer::Initialize(render::Renderer& renderer, const fs::Path& shaderDirectory)
{
    m_renderer = &renderer;
    const fs::Path directory =
        shaderDirectory.empty() ? fs::GetExecutableDirectory() / "shaders" : shaderDirectory;
    const std::vector<u8> vs = LoadShader(directory, "ImGui.vs");
    const std::vector<u8> ps = LoadShader(directory, "ImGui.ps");
    if (vs.empty() || ps.empty())
    {
        return false;
    }

    rhi::GraphicsPipelineDesc desc;
    desc.vertexShader = vs;
    desc.pixelShader = ps;
    desc.colorFormats[0] = rhi::Format::R8G8B8A8_UNORM;
    desc.colorCount = 1;
    desc.blend = rhi::BlendMode::AlphaBlend;
    desc.cull = rhi::CullMode::None;
    desc.debugName = "ImGui";
    m_pipeline = renderer.GetDevice().CreateGraphicsPipeline(desc);
    if (!m_pipeline)
    {
        return false;
    }

    ImGuiIO& io = ImGui::GetIO();
    io.BackendRendererName = "AetherEngine RHI";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
    ImGui::GetPlatformIO().DrawCallback_ResetRenderState = &ResetRenderStateMarker;
    return true;
}

void ImGuiRenderer::Shutdown()
{
    if (!m_renderer)
    {
        return;
    }
    if (ImGui::GetCurrentContext())
    {
        for (ImTextureData* texture : ImGui::GetPlatformIO().Textures)
        {
            if (texture->RefCount == 1)
            {
                DestroyTexture(*texture);
            }
        }
        ImGuiIO& io = ImGui::GetIO();
        io.BackendRendererName = nullptr;
        io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
        ImGui::GetPlatformIO().DrawCallback_ResetRenderState = nullptr;
    }
    if (m_renderer->IsInitialized())
    {
        m_renderer->GetDevice().Destroy(m_pipeline);
    }
    m_pipeline = {};
    m_drawData = nullptr;
    m_renderer = nullptr;
}

void ImGuiRenderer::DestroyTexture(ImTextureData& texture)
{
    const rhi::TextureHandle handle = HandleOf(texture);
    if (handle && m_renderer && m_renderer->IsInitialized())
    {
        m_renderer->GetDevice().Destroy(handle); // deferred until the GPU is done with it
    }
    texture.BackendUserData = nullptr;
    texture.SetTexID(ImTextureID_Invalid);
    texture.SetStatus(ImTextureStatus_Destroyed);
}

void ImGuiRenderer::UpdateTexture(ImTextureData& texture)
{
    if (texture.Status == ImTextureStatus_WantDestroy)
    {
        DestroyTexture(texture);
        return;
    }
    if (texture.Status != ImTextureStatus_WantCreate && texture.Status != ImTextureStatus_WantUpdates)
    {
        return;
    }

    // The RHI has no partial texture updates yet, so any change re-creates the whole texture. ImGui only
    // changes its font atlas when new glyphs or sizes are first used, so this is rare.
    std::vector<u8> expanded;
    const void* pixels = texture.GetPixels();
    if (texture.Format == ImTextureFormat_Alpha8)
    {
        const auto* alpha = static_cast<const u8*>(pixels);
        expanded.resize(static_cast<usize>(texture.Width) * texture.Height * 4u);
        for (usize i = 0; i < static_cast<usize>(texture.Width) * texture.Height; ++i)
        {
            expanded[i * 4 + 0] = 255;
            expanded[i * 4 + 1] = 255;
            expanded[i * 4 + 2] = 255;
            expanded[i * 4 + 3] = alpha[i];
        }
        pixels = expanded.data();
    }

    rhi::TextureDesc desc;
    desc.width = static_cast<u32>(texture.Width);
    desc.height = static_cast<u32>(texture.Height);
    desc.format = rhi::Format::R8G8B8A8_UNORM; // ImGui colours are already sRGB-encoded
    desc.usage = rhi::TextureUsage::ShaderResource;
    desc.debugName = "ImGui texture";
    rhi::IDevice& device = m_renderer->GetDevice();
    const rhi::TextureHandle created = device.CreateTexture(desc, pixels);
    if (!created)
    {
        AE_LOG_ERROR(kLog, "Could not create a {}x{} ImGui texture", texture.Width, texture.Height);
        return;
    }
    if (const rhi::TextureHandle old = HandleOf(texture))
    {
        device.Destroy(old);
    }
    texture.BackendUserData = reinterpret_cast<void*>(static_cast<uintptr_t>(created.value));
    texture.SetTexID(ToTextureId(device.GetBindlessIndex(created)));
    texture.SetStatus(ImTextureStatus_OK);
}

void ImGuiRenderer::Prepare(ImDrawData* drawData)
{
    m_drawData = drawData;
    if (drawData && drawData->Textures)
    {
        for (ImTextureData* texture : *drawData->Textures)
        {
            if (texture->Status != ImTextureStatus_OK)
            {
                UpdateTexture(*texture);
            }
        }
    }
}

void ImGuiRenderer::SetupRenderState(rhi::ICommandList& cmd) const
{
    cmd.SetPipeline(m_pipeline);
}

void ImGuiRenderer::RecordOverlay(render::RenderPassContext& context, u32 outputWidth, u32 outputHeight)
{
    m_lastDrawCount = 0;
    ImDrawData* drawData = m_drawData;
    m_drawData = nullptr; // valid for one frame only
    if (!drawData || drawData->TotalVtxCount == 0 || !m_pipeline)
    {
        return;
    }

    rhi::ICommandList& cmd = context.cmd;
    const u32 vertexBytes = static_cast<u32>(drawData->TotalVtxCount) * sizeof(ImDrawVert);
    const u32 indexBytes = static_cast<u32>(drawData->TotalIdxCount) * sizeof(ImDrawIdx);
    const rhi::DynamicAllocation vertices = cmd.AllocateDynamic(vertexBytes, 16);
    const rhi::DynamicAllocation indices = cmd.AllocateDynamic((indexBytes + 3u) & ~3u, 16);
    if (!vertices.IsValid() || !indices.IsValid() || vertices.bufferIndex != indices.bufferIndex)
    {
        AE_LOG_WARN(kLog, "The frame's upload memory is full; the UI is skipped this frame");
        return;
    }
    {
        auto* vertexOut = static_cast<u8*>(vertices.cpu);
        auto* indexOut = static_cast<u8*>(indices.cpu);
        for (const ImDrawList* list : drawData->CmdLists)
        {
            const usize vbytes = static_cast<usize>(list->VtxBuffer.Size) * sizeof(ImDrawVert);
            const usize ibytes = static_cast<usize>(list->IdxBuffer.Size) * sizeof(ImDrawIdx);
            std::memcpy(vertexOut, list->VtxBuffer.Data, vbytes);
            std::memcpy(indexOut, list->IdxBuffer.Data, ibytes);
            vertexOut += vbytes;
            indexOut += ibytes;
        }
    }

    const f32 left = drawData->DisplayPos.x;
    const f32 right = drawData->DisplayPos.x + drawData->DisplaySize.x;
    const f32 top = drawData->DisplayPos.y;
    const f32 bottom = drawData->DisplayPos.y + drawData->DisplaySize.y;
    ImGuiPush push{};
    push.scale = {2.0f / (right - left), 2.0f / (top - bottom)};
    push.translate = {-(right + left) / (right - left), -(top + bottom) / (top - bottom)};
    push.buffer = vertices.bufferIndex;

    SetupRenderState(cmd);
    const ImVec2 clipOffset = drawData->DisplayPos;
    const ImVec2 clipScale = drawData->FramebufferScale;
    const ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
    u32 globalVertex = 0;
    u32 globalIndex = 0;
    for (const ImDrawList* list : drawData->CmdLists)
    {
        for (const ImDrawCmd& command : list->CmdBuffer)
        {
            if (command.UserCallback)
            {
                if (command.UserCallback == platformIo.DrawCallback_ResetRenderState)
                {
                    SetupRenderState(cmd);
                }
                else
                {
                    command.UserCallback(list, &command);
                }
                continue;
            }
            const f32 x0 = std::max((command.ClipRect.x - clipOffset.x) * clipScale.x, 0.0f);
            const f32 y0 = std::max((command.ClipRect.y - clipOffset.y) * clipScale.y, 0.0f);
            const f32 x1 =
                std::min((command.ClipRect.z - clipOffset.x) * clipScale.x, static_cast<f32>(outputWidth));
            const f32 y1 =
                std::min((command.ClipRect.w - clipOffset.y) * clipScale.y, static_cast<f32>(outputHeight));
            if (x1 <= x0 || y1 <= y0 || command.ElemCount == 0)
            {
                continue;
            }
            const ImTextureID textureId = command.GetTexID();
            if (textureId == ImTextureID_Invalid)
            {
                continue;
            }
            cmd.SetScissor(static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0),
                           static_cast<u32>(y1 - y0));
            push.vertexOffset =
                vertices.offset + (globalVertex + command.VtxOffset) * static_cast<u32>(sizeof(ImDrawVert));
            push.indexOffset =
                indices.offset + (globalIndex + command.IdxOffset) * static_cast<u32>(sizeof(ImDrawIdx));
            push.texture = FromTextureId(textureId);
            cmd.PushConstants(push);
            cmd.Draw(command.ElemCount);
            ++m_lastDrawCount;
        }
        globalVertex += static_cast<u32>(list->VtxBuffer.Size);
        globalIndex += static_cast<u32>(list->IdxBuffer.Size);
    }
}

} // namespace aether::editor
