#pragma once

// A recording stand-in for the RHI, so the render graph can be tested without a GPU.
#include <aether/rhi/Device.h>

#include <string>
#include <vector>

namespace aether::test
{

class FakeCommandList final : public rhi::ICommandList
{
public:
    struct Barrier
    {
        rhi::TextureHandle texture;
        rhi::ResourceState state;
    };

    std::vector<Barrier> barriers;
    std::vector<rhi::RenderPassDesc> renderPasses;
    std::vector<std::string> events;
    u32 renderPassDepth = 0;

    void TextureBarrier(rhi::TextureHandle texture, rhi::ResourceState state) override
    {
        barriers.push_back({texture, state});
    }
    void FlushBarriers() override {}
    void BeginRenderPass(const rhi::RenderPassDesc& desc) override
    {
        renderPasses.push_back(desc);
        ++renderPassDepth;
    }
    void EndRenderPass() override { --renderPassDepth; }
    void SetViewport(f32, f32, f32, f32, f32, f32) override {}
    void SetScissor(i32, i32, u32, u32) override {}
    void SetPipeline(rhi::PipelineHandle) override {}
    void PushConstants(const void*, u32, u32) override {}
    void SetConstantBuffer(u32, rhi::BufferHandle, u64) override {}
    void SetDynamicConstants(u32, const void*, u32) override {}
    rhi::DynamicAllocation AllocateDynamic(u32, u32) override { return {}; }
    void SetIndexBuffer(rhi::BufferHandle, rhi::IndexFormat, u64) override {}
    void Draw(u32, u32, u32, u32) override {}
    void DrawIndexed(u32, u32, u32, i32, u32) override {}
    void CopyBuffer(rhi::BufferHandle, u64, rhi::BufferHandle, u64, u64) override {}
    void CopyTextureToBuffer(rhi::BufferHandle, rhi::TextureHandle) override {}
    void BeginEvent(std::string_view name) override { events.emplace_back(name); }
    void EndEvent() override {}
};

class FakeDevice final : public rhi::IDevice
{
public:
    std::vector<rhi::TextureDesc> createdTextures;
    u32 destroyedTextures = 0;
    FakeCommandList commandList;

    const rhi::DeviceInfo& GetInfo() const override { return m_info; }
    rhi::BufferHandle CreateBuffer(const rhi::BufferDesc&, const void*) override { return {}; }
    using rhi::IDevice::CreateTexture;
    rhi::TextureHandle CreateTexture(const rhi::TextureDesc& desc,
                                     std::span<const rhi::TextureSubresourceData>) override
    {
        createdTextures.push_back(desc);
        createdTextures.back().debugName = {};
        return m_textures.Allocate(desc);
    }
    rhi::PipelineHandle CreateGraphicsPipeline(const rhi::GraphicsPipelineDesc&) override { return {}; }
    void Destroy(rhi::BufferHandle) override {}
    void Destroy(rhi::TextureHandle texture) override
    {
        if (m_textures.Free(texture))
        {
            ++destroyedTextures;
        }
    }
    void Destroy(rhi::PipelineHandle) override {}
    rhi::BindlessIndex GetBindlessIndex(rhi::BufferHandle) const override
    {
        return rhi::kInvalidBindlessIndex;
    }
    rhi::BindlessIndex GetBindlessIndex(rhi::TextureHandle texture) const override
    {
        return m_textures.IsAlive(texture) ? texture.GetIndex() : rhi::kInvalidBindlessIndex;
    }
    const rhi::TextureDesc* GetTextureDesc(rhi::TextureHandle texture) const override
    {
        return m_textures.Get(texture);
    }
    void* GetMappedData(rhi::BufferHandle) const override { return nullptr; }
    std::unique_ptr<rhi::ISwapChain> CreateSwapChain(const rhi::SwapChainDesc&) override { return nullptr; }
    rhi::ICommandList& BeginFrame() override { return commandList; }
    void EndFrame(rhi::ISwapChain*) override { ++m_frame; }
    void WaitIdle() override {}
    u64 GetFrameNumber() const override { return m_frame; }
    u32 GetDebugErrorCount() const override { return 0; }

    u32 LiveTextureCount() const { return m_textures.Count(); }

    // Handle for an "external" texture such as a back buffer.
    rhi::TextureHandle MakeExternalTexture()
    {
        rhi::TextureDesc desc;
        desc.usage = rhi::TextureUsage::RenderTarget;
        return m_textures.Allocate(desc);
    }

private:
    rhi::DeviceInfo m_info{"Fake device", 0, true};
    HandlePool<rhi::TextureDesc, rhi::TextureTag> m_textures;
    u64 m_frame = 0;
};

} // namespace aether::test
