#pragma once

#include <aether/core/Handle.h>
#include <aether/core/Types.h>
#include <aether/math/Vec.h>

#include <array>
#include <span>
#include <string_view>
#include <type_traits>

// Types shared by the RHI interface and everything built on it (the render graph, the renderer).
// Nothing here includes a D3D12 header: the backend lives in engine/rhi/src/d3d12.
namespace aether::rhi
{

using BufferHandle = Handle<struct BufferTag>;
using TextureHandle = Handle<struct TextureTag>;
using PipelineHandle = Handle<struct PipelineTag>;

// Index into the shader-visible descriptor heap, read in HLSL as ResourceDescriptorHeap[index].
using BindlessIndex = u32;
inline constexpr BindlessIndex kInvalidBindlessIndex = 0xFFFFFFFFu;

inline constexpr u32 kMaxFramesInFlight = 2;
inline constexpr u32 kMaxColorAttachments = 8;
// 32-bit root constants at register b0, set with ICommandList::PushConstants.
inline constexpr u32 kMaxPushConstantBytes = 64;
// Root constant buffers at b1 and b2, set with SetConstantBuffer or SetDynamicConstants.
inline constexpr u32 kConstantBufferSlotCount = 2;
inline constexpr u32 kConstantBufferAlignment = 256;
// Row pitch alignment for texture <-> buffer copies.
inline constexpr u32 kTextureCopyPitchAlignment = 256;

template<typename E>
    requires std::is_enum_v<E>
constexpr bool HasFlag(E value, E flag)
{
    using U = std::underlying_type_t<E>;
    return (static_cast<U>(value) & static_cast<U>(flag)) != 0;
}

#define AE_ENUM_FLAGS(E)                                                                                     \
    constexpr E operator|(E a, E b)                                                                          \
    {                                                                                                        \
        return static_cast<E>(static_cast<std::underlying_type_t<E>>(a) |                                    \
                              static_cast<std::underlying_type_t<E>>(b));                                    \
    }                                                                                                        \
    constexpr E& operator|=(E& a, E b)                                                                       \
    {                                                                                                        \
        return a = a | b;                                                                                    \
    }

enum class Format : u8
{
    Unknown,
    R8G8B8A8_UNORM,
    R8G8B8A8_SRGB,
    B8G8R8A8_UNORM,
    B8G8R8A8_SRGB,
    R16G16B16A16_FLOAT,
    R32G32B32A32_FLOAT,
    R11G11B10_FLOAT,
    R32_FLOAT,
    R32_UINT,
    R16_UINT,
    D32_FLOAT,
    D24_UNORM_S8_UINT,
    R8_UNORM,
    // Block-compressed (4x4 pixel blocks); sampled only.
    BC1_UNORM,
    BC1_SRGB,
    BC3_UNORM,
    BC3_SRGB,
    BC4_UNORM,
    BC5_UNORM,
    BC6H_UF16,
    BC7_UNORM,
    BC7_SRGB,
    Count,
};

struct FormatInfo
{
    std::string_view name;
    u32 bytesPerPixel = 0; // bytes per 4x4 block for compressed formats
    bool isDepth = false;
    bool hasStencil = false;
    bool isSrgb = false;
    bool isCompressed = false;
};

const FormatInfo& GetFormatInfo(Format format);
inline bool IsDepthFormat(Format format)
{
    return GetFormatInfo(format).isDepth;
}

// Bytes per row of a texture copied into a buffer, rounded up to kTextureCopyPitchAlignment.
u32 GetTextureCopyRowPitch(Format format, u32 width);
// Tightly packed bytes per row (of 4x4 blocks, for compressed formats) and the number of such rows.
u32 GetTightRowPitch(Format format, u32 width);
u32 GetRowCount(Format format, u32 height);

enum class MemoryType : u8
{
    GpuOnly,  // fastest for the GPU; filled through an upload at creation
    Upload,   // CPU writes, GPU reads; persistently mapped
    Readback, // GPU writes, CPU reads; persistently mapped
};

enum class BufferUsage : u8
{
    None = 0,
    Index = 1 << 0,
    Constant = 1 << 1,
    ShaderResource = 1 << 2, // bindless StructuredBuffer (stride > 0) or ByteAddressBuffer (stride 0)
    UnorderedAccess = 1 << 3,
};
AE_ENUM_FLAGS(BufferUsage)

struct BufferDesc
{
    u64 size = 0;
    u32 stride = 0; // element size for structured buffers, 0 for raw (ByteAddressBuffer) buffers
    BufferUsage usage = BufferUsage::ShaderResource;
    MemoryType memory = MemoryType::GpuOnly;
    std::string_view debugName;
};

enum class TextureUsage : u8
{
    None = 0,
    ShaderResource = 1 << 0,
    RenderTarget = 1 << 1,
    DepthStencil = 1 << 2,
    UnorderedAccess = 1 << 3,
};
AE_ENUM_FLAGS(TextureUsage)

struct ClearValue
{
    Vec4 color = {0.0f, 0.0f, 0.0f, 1.0f};
    f32 depth = 1.0f;
    u8 stencil = 0;

    friend constexpr bool operator==(const ClearValue&, const ClearValue&) = default;
};

// The initial contents of one mip level, rows (of blocks) `rowPitch` bytes apart (0 = tightly packed).
struct TextureSubresourceData
{
    const void* data = nullptr;
    u32 rowPitch = 0;
};

struct TextureDesc
{
    u32 width = 1;
    u32 height = 1;
    u16 mipLevels = 1;
    Format format = Format::R8G8B8A8_UNORM;
    TextureUsage usage = TextureUsage::ShaderResource;
    ClearValue clearValue; // optimized clear value for render targets and depth buffers
    std::string_view debugName;
};

// The state a resource must be in for a use. Buffers in D3D12 promote and decay between read states on
// their own, so only textures are transitioned explicitly.
enum class ResourceState : u8
{
    Common,
    RenderTarget,
    DepthWrite,
    DepthRead,      // depth test without writes; may also be sampled
    ShaderResource, // sampled in any shader stage
    UnorderedAccess,
    CopySource,
    CopyDest,
    Present,
};

std::string_view ToString(ResourceState state);

enum class LoadOp : u8
{
    Load,     // keep the previous contents
    Clear,    // clear to the attachment's clear value
    DontCare, // contents are undefined; use when every pixel is overwritten
};

enum class CullMode : u8
{
    None,
    Back,
    Front,
};

enum class BlendMode : u8
{
    Opaque,
    AlphaBlend,    // src * a + dst * (1 - a)
    Premultiplied, // src + dst * (1 - a)
    Additive,      // src * a + dst
};

enum class CompareOp : u8
{
    Never,
    Less,
    LessEqual,
    Equal,
    GreaterEqual,
    Greater,
    Always,
};

enum class PrimitiveTopology : u8
{
    TriangleList,
    TriangleStrip,
    LineList,
};

enum class IndexFormat : u8
{
    U16,
    U32,
};

struct DepthState
{
    bool testEnable = false;
    bool writeEnable = false;
    CompareOp compare = CompareOp::LessEqual;
};

// DXIL bytecode as produced by dxc (see engine/render/shaders and aether_compile_shaders in CMake).
using ShaderBytecode = std::span<const u8>;

// Every pipeline uses the engine's single bindless root signature: push constants at b0, root constant
// buffers at b1 and b2, resources through ResourceDescriptorHeap[], and static samplers s0..s3 (see
// engine/render/shaders/Common.hlsli). Vertices are pulled from buffers in the vertex shader, so there is
// no input layout.
struct GraphicsPipelineDesc
{
    ShaderBytecode vertexShader;
    ShaderBytecode pixelShader;
    std::array<Format, kMaxColorAttachments> colorFormats{};
    u32 colorCount = 0;
    Format depthFormat = Format::Unknown;
    BlendMode blend = BlendMode::Opaque;
    CullMode cull = CullMode::Back;
    bool frontCounterClockwise = true; // right-handed engine: counter-clockwise triangles face the camera
    DepthState depth;
    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    std::string_view debugName;
};

struct ColorAttachment
{
    TextureHandle texture;
    LoadOp load = LoadOp::Load;
    Vec4 clearColor = {0.0f, 0.0f, 0.0f, 1.0f};
};

struct DepthAttachment
{
    TextureHandle texture; // null: no depth buffer
    LoadOp load = LoadOp::Load;
    f32 clearDepth = 1.0f;
    bool readOnly = false; // depth test without writes (texture must be in DepthRead)
};

struct RenderPassDesc
{
    std::array<ColorAttachment, kMaxColorAttachments> colors{};
    u32 colorCount = 0;
    DepthAttachment depth;
};

// A piece of the per-frame upload ring, valid until the GPU finishes the frame it was allocated in.
struct DynamicAllocation
{
    void* cpu = nullptr;
    u64 gpuAddress = 0;
    u32 offset = 0; // byte offset inside the ring buffer, for reading it as a ByteAddressBuffer
    u32 size = 0;
    BindlessIndex bufferIndex = kInvalidBindlessIndex; // ByteAddressBuffer view of the whole ring

    bool IsValid() const { return cpu != nullptr; }
};

} // namespace aether::rhi
