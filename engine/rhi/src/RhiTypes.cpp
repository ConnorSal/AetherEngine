#include <aether/core/Assert.h>
#include <aether/rhi/RhiTypes.h>

namespace aether::rhi
{
namespace
{

constexpr FormatInfo kFormatInfos[] = {
    {"Unknown", 0, false, false, false},
    {"R8G8B8A8_UNORM", 4, false, false, false},
    {"R8G8B8A8_SRGB", 4, false, false, true},
    {"B8G8R8A8_UNORM", 4, false, false, false},
    {"B8G8R8A8_SRGB", 4, false, false, true},
    {"R16G16B16A16_FLOAT", 8, false, false, false},
    {"R32G32B32A32_FLOAT", 16, false, false, false},
    {"R11G11B10_FLOAT", 4, false, false, false},
    {"R32_FLOAT", 4, false, false, false},
    {"R32_UINT", 4, false, false, false},
    {"R16_UINT", 2, false, false, false},
    {"D32_FLOAT", 4, true, false, false},
    {"D24_UNORM_S8_UINT", 4, true, true, false},
    {"R8_UNORM", 1, false, false, false},
    {"BC1_UNORM", 8, false, false, false, true},
    {"BC1_SRGB", 8, false, false, true, true},
    {"BC3_UNORM", 16, false, false, false, true},
    {"BC3_SRGB", 16, false, false, true, true},
    {"BC4_UNORM", 8, false, false, false, true},
    {"BC5_UNORM", 16, false, false, false, true},
    {"BC6H_UF16", 16, false, false, false, true},
    {"BC7_UNORM", 16, false, false, false, true},
    {"BC7_SRGB", 16, false, false, true, true},
};
static_assert(std::size(kFormatInfos) == static_cast<usize>(Format::Count),
              "kFormatInfos must have one entry per Format");

} // namespace

const FormatInfo& GetFormatInfo(Format format)
{
    const auto index = static_cast<usize>(format);
    AE_ASSERT_MSG(index < std::size(kFormatInfos), "invalid format {}", index);
    return kFormatInfos[index < std::size(kFormatInfos) ? index : 0];
}

u32 GetTightRowPitch(Format format, u32 width)
{
    const FormatInfo& info = GetFormatInfo(format);
    return info.isCompressed ? (width + 3u) / 4u * info.bytesPerPixel : width * info.bytesPerPixel;
}

u32 GetRowCount(Format format, u32 height)
{
    return GetFormatInfo(format).isCompressed ? (height + 3u) / 4u : height;
}

u32 GetTextureCopyRowPitch(Format format, u32 width)
{
    const u32 rowBytes = GetTightRowPitch(format, width);
    return (rowBytes + kTextureCopyPitchAlignment - 1u) / kTextureCopyPitchAlignment *
           kTextureCopyPitchAlignment;
}

std::string_view ToString(ResourceState state)
{
    switch (state)
    {
    case ResourceState::Common:
        return "Common";
    case ResourceState::RenderTarget:
        return "RenderTarget";
    case ResourceState::DepthWrite:
        return "DepthWrite";
    case ResourceState::DepthRead:
        return "DepthRead";
    case ResourceState::ShaderResource:
        return "ShaderResource";
    case ResourceState::UnorderedAccess:
        return "UnorderedAccess";
    case ResourceState::CopySource:
        return "CopySource";
    case ResourceState::CopyDest:
        return "CopyDest";
    case ResourceState::Present:
        return "Present";
    }
    return "?";
}

} // namespace aether::rhi
