#pragma once

#include <aether/rhi/Device.h>

#include "D3D12Common.h"

#include <array>
#include <memory>

namespace aether::rhi::d3d12
{

class D3D12Device;

struct BufferResource
{
    ComPtr<ID3D12Resource> resource;
    u64 size = 0;
    u32 stride = 0;
    BufferUsage usage = BufferUsage::None;
    MemoryType memory = MemoryType::GpuOnly;
    void* mapped = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS gpuAddress = 0;
    u32 srv = kInvalidDescriptor;
};

struct TextureResource
{
    ComPtr<ID3D12Resource> resource;
    TextureDesc desc; // debugName is cleared: the caller's string does not outlive the call
    ResourceState state = ResourceState::Common;
    u32 rtv = kInvalidDescriptor;
    u32 dsv = kInvalidDescriptor;
    u32 dsvReadOnly = kInvalidDescriptor;
    u32 srv = kInvalidDescriptor;
};

struct PipelineResource
{
    ComPtr<ID3D12PipelineState> pipelineState;
    D3D_PRIMITIVE_TOPOLOGY topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
};

class D3D12CommandList final : public ICommandList
{
public:
    explicit D3D12CommandList(D3D12Device& device);

    bool Initialize();
    void Begin(ID3D12CommandAllocator* allocator);
    void Close();
    ID3D12GraphicsCommandList* GetNative() const { return m_list.Get(); }

    void TextureBarrier(TextureHandle texture, ResourceState state) override;
    void FlushBarriers() override;
    void BeginRenderPass(const RenderPassDesc& desc) override;
    void EndRenderPass() override;
    void SetViewport(f32 x, f32 y, f32 width, f32 height, f32 minDepth, f32 maxDepth) override;
    void SetScissor(i32 x, i32 y, u32 width, u32 height) override;
    void SetPipeline(PipelineHandle pipeline) override;
    void PushConstants(const void* data, u32 sizeBytes, u32 offsetBytes) override;
    void SetConstantBuffer(u32 slot, BufferHandle buffer, u64 offset) override;
    void SetDynamicConstants(u32 slot, const void* data, u32 sizeBytes) override;
    DynamicAllocation AllocateDynamic(u32 sizeBytes, u32 alignment) override;
    void SetIndexBuffer(BufferHandle buffer, IndexFormat format, u64 offset) override;
    void Draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance) override;
    void DrawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 baseVertex,
                     u32 firstInstance) override;
    void CopyBuffer(BufferHandle dst, u64 dstOffset, BufferHandle src, u64 srcOffset, u64 size) override;
    void CopyTextureToBuffer(BufferHandle dst, TextureHandle src) override;
    void BeginEvent(std::string_view name) override;
    void EndEvent() override;

private:
    D3D12Device& m_device;
    ComPtr<ID3D12GraphicsCommandList> m_list;
    std::vector<D3D12_RESOURCE_BARRIER> m_pendingBarriers;
    bool m_inRenderPass = false;
};

class D3D12SwapChain final : public ISwapChain
{
public:
    explicit D3D12SwapChain(D3D12Device& device);
    ~D3D12SwapChain() override;

    bool Initialize(const SwapChainDesc& desc);
    void Present();

    TextureHandle GetCurrentBackBuffer() const override;
    u32 GetWidth() const override { return m_width; }
    u32 GetHeight() const override { return m_height; }
    Format GetFormat() const override { return m_format; }
    bool Resize(u32 width, u32 height) override;
    void SetVsync(bool enabled) override { m_vsync = enabled; }
    bool GetVsync() const override { return m_vsync; }

private:
    bool AcquireBackBuffers();
    void ReleaseBackBuffers();

    D3D12Device& m_device;
    ComPtr<IDXGISwapChain3> m_swapChain;
    std::vector<TextureHandle> m_backBuffers;
    u32 m_width = 0;
    u32 m_height = 0;
    u32 m_bufferCount = 0;
    Format m_format = Format::Unknown;
    bool m_vsync = true;
    bool m_tearingSupported = false;
};

class D3D12Device final : public IDevice
{
public:
    D3D12Device();
    ~D3D12Device() override;

    bool Initialize(const DeviceDesc& desc);

    // IDevice
    const DeviceInfo& GetInfo() const override { return m_info; }
    BufferHandle CreateBuffer(const BufferDesc& desc, const void* initialData) override;
    using IDevice::CreateTexture;
    TextureHandle CreateTexture(const TextureDesc& desc,
                                std::span<const TextureSubresourceData> initialData) override;
    PipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    void Destroy(BufferHandle buffer) override;
    void Destroy(TextureHandle texture) override;
    void Destroy(PipelineHandle pipeline) override;
    BindlessIndex GetBindlessIndex(BufferHandle buffer) const override;
    BindlessIndex GetBindlessIndex(TextureHandle texture) const override;
    const TextureDesc* GetTextureDesc(TextureHandle texture) const override;
    void* GetMappedData(BufferHandle buffer) const override;
    std::unique_ptr<ISwapChain> CreateSwapChain(const SwapChainDesc& desc) override;
    ICommandList& BeginFrame() override;
    void EndFrame(ISwapChain* swapChain) override;
    void WaitIdle() override;
    u64 GetFrameNumber() const override { return m_frameNumber; }
    u32 GetDebugErrorCount() const override { return m_debugErrorCount; }

    // Backend internals, used by the command list and the swap chain.
    ID3D12Device* GetNative() const { return m_device.Get(); }
    IDXGIFactory6* GetFactory() const { return m_factory.Get(); }
    ID3D12CommandQueue* GetQueue() const { return m_queue.Get(); }
    ID3D12RootSignature* GetRootSignature() const { return m_rootSignature.Get(); }
    DescriptorHeap& GetRtvHeap() { return m_rtvHeap; }
    DescriptorHeap& GetDsvHeap() { return m_dsvHeap; }
    DescriptorHeap& GetResourceHeap() { return m_resourceHeap; }

    BufferResource* GetBuffer(BufferHandle handle) { return m_buffers.Get(handle); }
    TextureResource* GetTexture(TextureHandle handle) { return m_textures.Get(handle); }
    PipelineResource* GetPipeline(PipelineHandle handle) { return m_pipelines.Get(handle); }

    // Wraps a resource owned elsewhere (swap chain buffers) as a texture with a render target view.
    TextureHandle RegisterExternalTexture(ComPtr<ID3D12Resource> resource, const TextureDesc& desc,
                                          ResourceState state);
    // Releases a texture right away. Only safe when the GPU is idle.
    void DestroyImmediately(TextureHandle texture);

    DynamicAllocation AllocateDynamic(u32 sizeBytes, u32 alignment);

    void OnDebugMessage(D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id, const char* text);

private:
    struct PendingRelease
    {
        u64 fenceValue = 0;
        ComPtr<ID3D12Pageable> object;
        u32 rtv = kInvalidDescriptor;
        u32 dsv = kInvalidDescriptor;
        u32 dsvReadOnly = kInvalidDescriptor;
        u32 srv = kInvalidDescriptor;
    };

    void LoadAgilityRuntime();
    bool CreateFactory(bool debug);
    bool CreateDeviceForAdapter(IDXGIAdapter1* adapter);
    bool PickAdapter(bool useWarp);
    bool CheckFeatures();
    void SetupDebugMessages();
    bool CreateRootSignature();
    bool CreateDynamicRing(u32 bytesPerFrame);
    bool CreateTextureViews(TextureResource& texture);
    void DestroyViews(TextureResource& texture);

    // Records work on a separate list, submits it and waits (initial data uploads).
    template<typename RecordFn>
    bool ExecuteImmediate(RecordFn&& record);

    void Signal(u64& outValue);
    void WaitForFence(u64 value);
    void ProcessPendingReleases(u64 completedValue);
    void QueueRelease(PendingRelease release);

    DeviceDesc m_desc;
    DeviceInfo m_info;

    // The Agility SDK runtime from <exe>/D3D12/, when the OS accepts it. Null: the OS's own D3D12 runtime.
    ComPtr<ID3D12DeviceFactory> m_deviceFactory;
    ComPtr<IDXGIFactory6> m_factory;
    ComPtr<IDXGIAdapter1> m_adapter;
    ComPtr<ID3D12Device> m_device;
    ComPtr<ID3D12CommandQueue> m_queue;
    ComPtr<ID3D12RootSignature> m_rootSignature;
    ComPtr<ID3D12Fence> m_fence;
    HANDLE m_fenceEvent = nullptr;
    u64 m_lastSignaledValue = 0;
    DWORD m_debugCallbackCookie = 0;
    bool m_hasDebugCallback = false;
    u32 m_debugErrorCount = 0;

    DescriptorHeap m_rtvHeap;
    DescriptorHeap m_dsvHeap;
    DescriptorHeap m_resourceHeap;

    HandlePool<BufferResource, BufferTag> m_buffers;
    HandlePool<TextureResource, TextureTag> m_textures;
    HandlePool<PipelineResource, PipelineTag> m_pipelines;
    std::vector<PendingRelease> m_pendingReleases;

    struct FrameContext
    {
        ComPtr<ID3D12CommandAllocator> allocator;
        u64 fenceValue = 0;
    };
    std::array<FrameContext, kMaxFramesInFlight> m_frames;
    std::unique_ptr<D3D12CommandList> m_commandList;
    u64 m_frameNumber = 0;
    u32 m_frameSlot = 0;
    bool m_inFrame = false;

    ComPtr<ID3D12CommandAllocator> m_immediateAllocator;
    ComPtr<ID3D12GraphicsCommandList> m_immediateList;

    // Upload ring for dynamic data: kMaxFramesInFlight regions of m_ringBytesPerFrame bytes.
    ComPtr<ID3D12Resource> m_ring;
    u8* m_ringMapped = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS m_ringGpuAddress = 0;
    u32 m_ringBytesPerFrame = 0;
    u32 m_ringOffset = 0; // inside the current frame's region
    u32 m_ringSrv = kInvalidDescriptor;
};

} // namespace aether::rhi::d3d12
