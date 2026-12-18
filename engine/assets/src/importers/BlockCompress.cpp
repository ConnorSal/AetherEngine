#include <aether/jobs/JobSystem.h>

#include "Importers.h"

#include <atomic>
#include <cstring>
#include <format>

#if defined(AETHER_HAS_DIRECTXTEX)
#    include <DirectXTex.h>
#endif

// BC1 to BC7 compression with DirectXTex's CPU encoders. A level is cut into strips of block rows that are
// compressed in parallel on the job system, so a large texture uses every core.
namespace aether::assets::detail
{

#if defined(AETHER_HAS_DIRECTXTEX)

namespace
{

DXGI_FORMAT ToDxgi(PixelFormat format)
{
    switch (format)
    {
    case PixelFormat::BC1:
        return DXGI_FORMAT_BC1_UNORM;
    case PixelFormat::BC1_SRGB:
        return DXGI_FORMAT_BC1_UNORM_SRGB;
    case PixelFormat::BC3:
        return DXGI_FORMAT_BC3_UNORM;
    case PixelFormat::BC3_SRGB:
        return DXGI_FORMAT_BC3_UNORM_SRGB;
    case PixelFormat::BC4:
        return DXGI_FORMAT_BC4_UNORM;
    case PixelFormat::BC5:
        return DXGI_FORMAT_BC5_UNORM;
    case PixelFormat::BC6H_UF16:
        return DXGI_FORMAT_BC6H_UF16;
    case PixelFormat::BC7:
        return DXGI_FORMAT_BC7_UNORM;
    case PixelFormat::BC7_SRGB:
        return DXGI_FORMAT_BC7_UNORM_SRGB;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

} // namespace

bool HasBlockCompressor()
{
    return true;
}

bool CompressBlocks(PixelFormat format, u32 width, u32 height, const void* pixels, CompressionQuality quality,
                    jobs::JobSystem* jobs, std::vector<u8>& out, std::string& error)
{
    const DXGI_FORMAT target = ToDxgi(format);
    const PixelFormatInfo& info = GetPixelFormatInfo(format);
    if (target == DXGI_FORMAT_UNKNOWN || !info.compressed)
    {
        error = std::format("{} is not a block-compressed format", info.name);
        return false;
    }
    const bool floatInput = format == PixelFormat::BC6H_UF16;
    // sRGB in and out: DirectXTex keeps the values as they are.
    const DXGI_FORMAT source = floatInput  ? DXGI_FORMAT_R32G32B32A32_FLOAT
                               : info.srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
                                           : DXGI_FORMAT_R8G8B8A8_UNORM;
    const usize sourcePixelBytes = floatInput ? 16 : 4;
    const usize sourceRowPitch = static_cast<usize>(width) * sourcePixelBytes;

    const u32 blockRows = GetRowCount(format, height);
    const u32 outRowPitch = GetRowPitch(format, width);
    out.assign(static_cast<usize>(blockRows) * outRowPitch, 0);

    DirectX::TEX_COMPRESS_FLAGS flags = DirectX::TEX_COMPRESS_DEFAULT;
    if (quality == CompressionQuality::Fast)
    {
        flags |= DirectX::TEX_COMPRESS_BC7_QUICK;
    }

    std::atomic<bool> failed{false};
    std::atomic<i32> failure{0};
    const auto compressRows = [&](u32 firstBlockRow, u32 endBlockRow)
    {
        const u32 y = firstBlockRow * 4;
        const u32 stripHeight = std::min(endBlockRow * 4, height) - y;
        DirectX::Image strip{};
        strip.width = width;
        strip.height = stripHeight;
        strip.format = source;
        strip.rowPitch = sourceRowPitch;
        strip.slicePitch = sourceRowPitch * stripHeight;
        strip.pixels = const_cast<u8*>(static_cast<const u8*>(pixels) + sourceRowPitch * y);

        DirectX::ScratchImage compressed;
        const HRESULT hr =
            DirectX::Compress(strip, target, flags, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
        if (FAILED(hr))
        {
            failure = static_cast<i32>(hr);
            failed = true;
            return;
        }
        const DirectX::Image* result = compressed.GetImage(0, 0, 0);
        const u32 rows = endBlockRow - firstBlockRow;
        for (u32 row = 0; row < rows; ++row)
        {
            std::memcpy(out.data() + static_cast<usize>(firstBlockRow + row) * outRowPitch,
                        result->pixels + static_cast<usize>(row) * result->rowPitch, outRowPitch);
        }
    };

    // Strips of 8 block rows (32 pixel rows): small enough to spread a 1024 texture over 32 jobs.
    constexpr u32 kBlockRowsPerStrip = 8;
    if (jobs && blockRows > kBlockRowsPerStrip)
    {
        jobs->ParallelFor(blockRows, kBlockRowsPerStrip, compressRows);
    }
    else
    {
        compressRows(0, blockRows);
    }
    if (failed)
    {
        error = std::format("DirectXTex Compress to {} failed (HRESULT 0x{:08X})", info.name,
                            static_cast<u32>(failure.load()));
        return false;
    }
    return true;
}

#else

bool HasBlockCompressor()
{
    return false;
}

bool CompressBlocks(PixelFormat, u32, u32, const void*, CompressionQuality, jobs::JobSystem*,
                    std::vector<u8>&, std::string& error)
{
    error = "this build has no block compressor (DirectXTex)";
    return false;
}

#endif

} // namespace aether::assets::detail
