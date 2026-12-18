#pragma once

#include <aether/rhi/RhiTypes.h>

#include <memory>
#include <string>
#include <string_view>

namespace aether::rhi
{

// Records GPU work for one frame. Get it from IDevice::BeginFrame(); it is submitted by EndFrame().
// Recording is single-threaded for now (one direct command list per frame).
class ICommandList
{
public:
    virtual ~ICommandList() = default;

    // Moves a texture into `state`. The device tracks every texture's current state, so this is a no-op
    // when the texture is already there. Barriers are batched and flushed before the next draw, copy or
    // render pass.
    virtual void TextureBarrier(TextureHandle texture, ResourceState state) = 0;
    virtual void FlushBarriers() = 0;

    // Binds the attachments, applies their load ops and sets the viewport and scissor to the size of the
    // first attachment. Attachments must already be in RenderTarget / DepthWrite / DepthRead.
    virtual void BeginRenderPass(const RenderPassDesc& desc) = 0;
    virtual void EndRenderPass() = 0;

    virtual void SetViewport(f32 x, f32 y, f32 width, f32 height, f32 minDepth = 0.0f,
                             f32 maxDepth = 1.0f) = 0;
    virtual void SetScissor(i32 x, i32 y, u32 width, u32 height) = 0;

    virtual void SetPipeline(PipelineHandle pipeline) = 0;

    // Root constants at b0, at most kMaxPushConstantBytes, in 4-byte units.
    virtual void PushConstants(const void* data, u32 sizeBytes, u32 offsetBytes = 0) = 0;
    template<typename T>
    void PushConstants(const T& data)
    {
        static_assert(sizeof(T) % 4 == 0 && sizeof(T) <= kMaxPushConstantBytes);
        PushConstants(&data, sizeof(T));
    }

    // Root constant buffer at b1 (slot 0) or b2 (slot 1).
    virtual void SetConstantBuffer(u32 slot, BufferHandle buffer, u64 offset = 0) = 0;
    // Copies `data` into this frame's upload ring and binds it at b1 (slot 0) or b2 (slot 1).
    virtual void SetDynamicConstants(u32 slot, const void* data, u32 sizeBytes) = 0;
    template<typename T>
    void SetDynamicConstants(u32 slot, const T& data)
    {
        SetDynamicConstants(slot, &data, sizeof(T));
    }

    // Scratch memory in this frame's upload ring (instance data, sprite batches). Returns an invalid
    // allocation when the ring is full.
    virtual DynamicAllocation AllocateDynamic(u32 sizeBytes, u32 alignment = 16) = 0;

    virtual void SetIndexBuffer(BufferHandle buffer, IndexFormat format, u64 offset = 0) = 0;

    virtual void Draw(u32 vertexCount, u32 instanceCount = 1, u32 firstVertex = 0, u32 firstInstance = 0) = 0;
    virtual void DrawIndexed(u32 indexCount, u32 instanceCount = 1, u32 firstIndex = 0, i32 baseVertex = 0,
                             u32 firstInstance = 0) = 0;

    virtual void CopyBuffer(BufferHandle dst, u64 dstOffset, BufferHandle src, u64 srcOffset, u64 size) = 0;
    // Copies mip 0 into a buffer with rows GetTextureCopyRowPitch() apart. The texture must be in
    // CopySource (call TextureBarrier first).
    virtual void CopyTextureToBuffer(BufferHandle dst, TextureHandle src) = 0;

    // Named regions for PIX and RenderDoc.
    virtual void BeginEvent(std::string_view name) = 0;
    virtual void EndEvent() = 0;
};

struct SwapChainDesc
{
    void* nativeWindow = nullptr; // HWND, from IWindow::GetNativeHandle()
    u32 width = 0;
    u32 height = 0;
    Format format = Format::R8G8B8A8_UNORM;
    u32 bufferCount = 3;
    bool vsync = true;
};

class ISwapChain
{
public:
    virtual ~ISwapChain() = default;

    // The back buffer to render into this frame. Its state is Present between frames.
    virtual TextureHandle GetCurrentBackBuffer() const = 0;
    virtual u32 GetWidth() const = 0;
    virtual u32 GetHeight() const = 0;
    virtual Format GetFormat() const = 0;

    // Waits for the GPU to go idle, then resizes the buffers. Ignores zero sizes (minimized windows).
    virtual bool Resize(u32 width, u32 height) = 0;

    virtual void SetVsync(bool enabled) = 0;
    virtual bool GetVsync() const = 0;
};

struct DeviceDesc
{
    // D3D12 debug layer: validation messages are forwarded to the log ("D3D12" category).
    bool enableDebugLayer = false;
    // GPU-based validation (slow; needs the debug layer).
    bool enableGpuValidation = false;
    // Use the WARP software rasterizer instead of a GPU (tests and machines without a GPU).
    bool useWarp = false;
    // Size of each frame's upload ring for dynamic constants and per-frame data.
    u32 dynamicMemoryPerFrame = 16u * 1024u * 1024u;
};

struct DeviceInfo
{
    std::string adapterName;
    u64 dedicatedVideoMemory = 0;
    bool isSoftware = false;
};

// Owns the GPU, the queue, the descriptor heaps and every resource. All calls from the main thread.
class IDevice
{
public:
    virtual ~IDevice() = default;

    virtual const DeviceInfo& GetInfo() const = 0;

    // Initial data is copied into GpuOnly buffers through a staging buffer, and written straight into
    // Upload buffers. Returns a null handle and logs on failure.
    virtual BufferHandle CreateBuffer(const BufferDesc& desc, const void* initialData = nullptr) = 0;
    // `initialData` is empty (no upload) or holds every mip level, from mip 0 down. Textures with initial
    // data end in ShaderResource (when sampled). Derived classes add `using IDevice::CreateTexture;`.
    virtual TextureHandle CreateTexture(const TextureDesc& desc,
                                        std::span<const TextureSubresourceData> initialData) = 0;
    // `initialData` holds mip 0 with rows `rowPitch` bytes apart (0 = tightly packed); for one-mip textures.
    TextureHandle CreateTexture(const TextureDesc& desc, const void* initialData = nullptr, u32 rowPitch = 0)
    {
        const TextureSubresourceData mip0{initialData, rowPitch};
        return CreateTexture(desc,
                             initialData ? std::span(&mip0, 1) : std::span<const TextureSubresourceData>());
    }
    virtual PipelineHandle CreateGraphicsPipeline(const GraphicsPipelineDesc& desc) = 0;

    // Destruction is deferred until the GPU has finished every frame that might use the resource.
    virtual void Destroy(BufferHandle buffer) = 0;
    virtual void Destroy(TextureHandle texture) = 0;
    virtual void Destroy(PipelineHandle pipeline) = 0;

    virtual BindlessIndex GetBindlessIndex(BufferHandle buffer) const = 0;
    virtual BindlessIndex GetBindlessIndex(TextureHandle texture) const = 0;
    virtual const TextureDesc* GetTextureDesc(TextureHandle texture) const = 0;
    // CPU pointer of an Upload or Readback buffer (persistently mapped), nullptr otherwise.
    virtual void* GetMappedData(BufferHandle buffer) const = 0;

    virtual std::unique_ptr<ISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;

    // Waits until the frame slot from kMaxFramesInFlight frames ago is free, releases deferred
    // destructions and returns the command list for this frame.
    virtual ICommandList& BeginFrame() = 0;
    // Submits the frame and presents `swapChain` (if not null).
    virtual void EndFrame(ISwapChain* swapChain = nullptr) = 0;
    // Blocks until the GPU has finished all submitted work.
    virtual void WaitIdle() = 0;

    // Frames started since creation.
    virtual u64 GetFrameNumber() const = 0;

    // Debug-layer errors and corruption messages seen so far (always 0 without the debug layer).
    virtual u32 GetDebugErrorCount() const = 0;
};

// Creates the D3D12 device. Returns nullptr and logs the reason when no adapter supports what the engine
// needs (feature level 12_0, shader model 6.6, resource binding tier 3).
std::unique_ptr<IDevice> CreateDevice(const DeviceDesc& desc);

} // namespace aether::rhi
