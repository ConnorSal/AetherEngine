#include <aether/jobs/JobSystem.h>

#include "Importers.h"
#include <stb_image.h>
#include <stb_image_resize2.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>

namespace aether::assets::detail
{
namespace
{

constexpr std::array<std::string_view, 6> kTextureExtensions = {"png", "jpg", "jpeg", "tga", "bmp", "hdr"};

f32 SrgbToLinear(f32 c)
{
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

u8 LinearToSrgb8(f32 c)
{
    c = std::clamp(c, 0.0f, 1.0f);
    const f32 s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
    return static_cast<u8>(std::lround(s * 255.0f));
}

u16 FloatToHalf(f32 value)
{
    const u32 bits = std::bit_cast<u32>(value);
    const u32 sign = (bits >> 16) & 0x8000u;
    const i32 exponent = static_cast<i32>((bits >> 23) & 0xFF) - 127 + 15;
    u32 mantissa = bits & 0x7FFFFFu;
    if (((bits >> 23) & 0xFF) == 0xFF) // inf or nan
    {
        return static_cast<u16>(sign | 0x7C00u | (mantissa ? 0x200u : 0u));
    }
    if (exponent >= 31)
    {
        return static_cast<u16>(sign | 0x7C00u); // too large: inf
    }
    if (exponent <= 0)
    {
        if (exponent < -10)
        {
            return static_cast<u16>(sign); // too small: zero
        }
        mantissa |= 0x800000u;
        const u32 shift = static_cast<u32>(14 - exponent);
        u32 half = mantissa >> shift;
        if ((mantissa >> (shift - 1)) & 1u) // round
        {
            ++half;
        }
        return static_cast<u16>(sign | half);
    }
    u32 half = sign | (static_cast<u32>(exponent) << 10) | (mantissa >> 13);
    if (mantissa & 0x1000u) // round to nearest
    {
        ++half;
    }
    return static_cast<u16>(half);
}

PixelFormat FormatFor(TextureType type, bool compressed)
{
    switch (type)
    {
    case TextureType::Color:
        return compressed ? PixelFormat::BC7_SRGB : PixelFormat::RGBA8_SRGB;
    case TextureType::NormalMap:
        return compressed ? PixelFormat::BC5 : PixelFormat::RGBA8;
    case TextureType::Linear:
        return compressed ? PixelFormat::BC7 : PixelFormat::RGBA8;
    case TextureType::SingleChannel:
        return compressed ? PixelFormat::BC4 : PixelFormat::R8;
    case TextureType::Hdr:
        return compressed ? PixelFormat::BC6H_UF16 : PixelFormat::RGBA16F;
    }
    return PixelFormat::RGBA8;
}

void FlipRows(std::span<u8> pixels, u32 rowBytes, u32 height)
{
    std::vector<u8> row(rowBytes);
    for (u32 y = 0; y < height / 2; ++y)
    {
        u8* top = pixels.data() + static_cast<usize>(y) * rowBytes;
        u8* bottom = pixels.data() + static_cast<usize>(height - 1 - y) * rowBytes;
        std::memcpy(row.data(), top, rowBytes);
        std::memcpy(top, bottom, rowBytes);
        std::memcpy(bottom, row.data(), rowBytes);
    }
}

// Resizes `image` in place. Colour is filtered in linear light with alpha weighting; data channel by channel.
void Resize(Image& image, u32 width, u32 height, TextureType type)
{
    if (image.width == width && image.height == height)
    {
        return;
    }
    const int w = static_cast<int>(image.width);
    const int h = static_cast<int>(image.height);
    if (image.isFloat)
    {
        std::vector<f32> resized(static_cast<usize>(width) * height * 4);
        stbir_resize_float_linear(image.rgba32f.data(), w, h, w * 16, resized.data(), static_cast<int>(width),
                                  static_cast<int>(height), static_cast<int>(width) * 16, STBIR_RGBA);
        image.rgba32f = std::move(resized);
    }
    else
    {
        std::vector<u8> resized(static_cast<usize>(width) * height * 4);
        if (type == TextureType::Color)
        {
            stbir_resize_uint8_srgb(image.rgba8.data(), w, h, w * 4, resized.data(), static_cast<int>(width),
                                    static_cast<int>(height), static_cast<int>(width) * 4, STBIR_RGBA);
        }
        else
        {
            stbir_resize_uint8_linear(image.rgba8.data(), w, h, w * 4, resized.data(),
                                      static_cast<int>(width), static_cast<int>(height),
                                      static_cast<int>(width) * 4, STBIR_4CHANNEL);
        }
        image.rgba8 = std::move(resized);
    }
    image.width = width;
    image.height = height;
}

// Normal maps: filtered vectors get shorter, so each mip level is renormalized.
void RenormalizeNormals(Image& image)
{
    for (usize i = 0; i + 3 < image.rgba8.size(); i += 4)
    {
        Vec3 n{image.rgba8[i] / 127.5f - 1.0f, image.rgba8[i + 1] / 127.5f - 1.0f,
               image.rgba8[i + 2] / 127.5f - 1.0f};
        const f32 length = Length(n);
        n = length > 1e-6f ? n * (1.0f / length) : Vec3{0.0f, 0.0f, 1.0f};
        image.rgba8[i] = static_cast<u8>(std::lround((n.x + 1.0f) * 127.5f));
        image.rgba8[i + 1] = static_cast<u8>(std::lround((n.y + 1.0f) * 127.5f));
        image.rgba8[i + 2] = static_cast<u8>(std::lround((n.z + 1.0f) * 127.5f));
    }
}

// The bytes of one level in an uncompressed format.
std::vector<u8> ConvertLevel(const Image& level, PixelFormat format)
{
    const usize pixelCount = static_cast<usize>(level.width) * level.height;
    switch (format)
    {
    case PixelFormat::R8:
    {
        std::vector<u8> out(pixelCount);
        for (usize i = 0; i < pixelCount; ++i)
        {
            out[i] = level.rgba8[i * 4];
        }
        return out;
    }
    case PixelFormat::RGBA16F:
    {
        std::vector<u8> out(pixelCount * 8);
        auto* halves = reinterpret_cast<u16*>(out.data());
        for (usize i = 0; i < pixelCount * 4; ++i)
        {
            halves[i] = FloatToHalf(level.rgba32f[i]);
        }
        return out;
    }
    default:
        return level.rgba8;
    }
}

class TextureImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Texture"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override { return kTextureExtensions; }
    AssetType GetMainType() const override { return AssetType::Texture; }
    const refl::TypeInfo* GetSettingsType() const override
    {
        return refl::TypeRegistry::Global().Get<TextureImportSettings>();
    }

    void InitSettings(void* settings, std::string_view assetPath) const override
    {
        auto& texture = *static_cast<TextureImportSettings*>(settings);
        std::string lower(assetPath);
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        const usize slash = lower.find_last_of('/');
        const std::string_view file =
            std::string_view(lower).substr(slash == std::string::npos ? 0 : slash + 1);
        if (file.ends_with(".hdr"))
        {
            texture.type = TextureType::Hdr;
        }
        else if (file.find("normal") != std::string_view::npos ||
                 file.find("_nrm") != std::string_view::npos || file.find("_n.") != std::string_view::npos)
        {
            texture.type = TextureType::NormalMap;
        }
        else if (file.find("roughness") != std::string_view::npos ||
                 file.find("metallic") != std::string_view::npos ||
                 file.find("occlusion") != std::string_view::npos ||
                 file.find("_orm") != std::string_view::npos)
        {
            texture.type = TextureType::Linear;
        }
    }

    bool Import(ImportContext& context) const override
    {
        Image image;
        std::string error;
        if (!DecodeImage(context.GetSource(), image, error))
        {
            context.Fail(error);
            return false;
        }
        TextureData texture;
        if (!BuildTexture(std::move(image), context.GetSettings<TextureImportSettings>(), context, texture))
        {
            return false;
        }
        context.AddAsset("", AssetType::Texture, Encode(texture));
        return true;
    }
};

} // namespace

bool DecodeImage(std::span<const u8> file, Image& image, std::string& error)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    const auto* bytes = file.data();
    const int size = static_cast<int>(file.size());
    if (stbi_is_hdr_from_memory(bytes, size))
    {
        f32* pixels = stbi_loadf_from_memory(bytes, size, &width, &height, &channels, 4);
        if (!pixels)
        {
            error = std::format("could not decode the image: {}", stbi_failure_reason());
            return false;
        }
        image.isFloat = true;
        image.rgba32f.assign(pixels, pixels + static_cast<usize>(width) * height * 4);
        stbi_image_free(pixels);
    }
    else
    {
        u8* pixels = stbi_load_from_memory(bytes, size, &width, &height, &channels, 4);
        if (!pixels)
        {
            error = std::format("could not decode the image: {}", stbi_failure_reason());
            return false;
        }
        image.rgba8.assign(pixels, pixels + static_cast<usize>(width) * height * 4);
        stbi_image_free(pixels);
    }
    image.width = static_cast<u32>(width);
    image.height = static_cast<u32>(height);
    return width > 0 && height > 0;
}

bool BuildTexture(Image image, const TextureImportSettings& settings, ImportContext& context,
                  TextureData& texture)
{
    TextureType type = settings.type;

    // Bring the pixels into the precision the type needs.
    if (type == TextureType::Hdr && !image.isFloat)
    {
        image.rgba32f.resize(image.rgba8.size());
        for (usize i = 0; i < image.rgba8.size(); ++i)
        {
            const f32 value = image.rgba8[i] / 255.0f;
            image.rgba32f[i] = (i % 4 == 3) ? value : SrgbToLinear(value);
        }
        image.rgba8.clear();
        image.isFloat = true;
    }
    else if (type != TextureType::Hdr && image.isFloat)
    {
        context.Warn("an HDR image imported as a low dynamic range texture: colours above 1 are clipped "
                     "(set the type to Hdr to keep them)");
        image.rgba8.resize(image.rgba32f.size());
        for (usize i = 0; i < image.rgba32f.size(); ++i)
        {
            const f32 value = image.rgba32f[i];
            image.rgba8[i] = (i % 4 == 3 || type != TextureType::Color)
                                 ? static_cast<u8>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f))
                                 : LinearToSrgb8(value);
        }
        image.rgba32f.clear();
        image.isFloat = false;
    }

    if (settings.flipVertically)
    {
        if (image.isFloat)
        {
            FlipRows({reinterpret_cast<u8*>(image.rgba32f.data()), image.rgba32f.size() * sizeof(f32)},
                     image.width * 16, image.height);
        }
        else
        {
            FlipRows(image.rgba8, image.width * 4, image.height);
        }
    }

    // Fit maxSize, keeping the aspect ratio.
    const u32 maxSize = std::max(settings.maxSize, 1u);
    if (image.width > maxSize || image.height > maxSize)
    {
        const f32 scale = static_cast<f32>(maxSize) / static_cast<f32>(std::max(image.width, image.height));
        Resize(image, std::max(1u, static_cast<u32>(image.width * scale)),
               std::max(1u, static_cast<u32>(image.height * scale)), type);
    }

    bool compressed = settings.compression == TextureCompression::Compressed;
    if (compressed && !HasBlockCompressor())
    {
        context.Warn("this build has no block compressor; the texture is stored uncompressed");
        compressed = false;
    }
    // Block-compressed textures need a top level whose size is a multiple of 4.
    if (compressed && (image.width % 4 != 0 || image.height % 4 != 0))
    {
        const u32 width = (image.width + 3) / 4 * 4;
        const u32 height = (image.height + 3) / 4 * 4;
        context.Warn(
            std::format("scaled from {}x{} to {}x{}: block compression needs sizes that are multiples "
                        "of 4",
                        image.width, image.height, width, height));
        Resize(image, width, height, type);
    }

    texture.format = FormatFor(type, compressed);
    texture.width = image.width;
    texture.height = image.height;

    // Kept in case compression fails and the texture has to be built again uncompressed.
    Image top;
    if (compressed)
    {
        top = image;
    }
    Image level = std::move(image);
    while (true)
    {
        if (type == TextureType::NormalMap && !texture.mips.empty())
        {
            RenormalizeNormals(level);
        }
        if (compressed)
        {
            std::vector<u8> blocks;
            std::string error;
            const void* pixels =
                level.isFloat ? static_cast<const void*>(level.rgba32f.data()) : level.rgba8.data();
            if (!CompressBlocks(texture.format, level.width, level.height, pixels, settings.quality,
                                context.GetJobs(), blocks, error))
            {
                // Start over uncompressed: every level must have the same format.
                context.Warn(
                    std::format("block compression failed ({}); the texture is stored uncompressed", error));
                TextureImportSettings uncompressed = settings;
                uncompressed.compression = TextureCompression::Uncompressed;
                uncompressed.flipVertically = false; // `top` is flipped already
                uncompressed.maxSize = std::max(top.width, top.height);
                texture = {};
                return BuildTexture(std::move(top), uncompressed, context, texture);
            }
            texture.AddMip(level.width, level.height, blocks);
        }
        else
        {
            texture.AddMip(level.width, level.height, ConvertLevel(level, texture.format));
        }

        if (!settings.generateMips || (level.width == 1 && level.height == 1))
        {
            break;
        }
        Resize(level, std::max(1u, level.width / 2), std::max(1u, level.height / 2), type);
    }
    return true;
}

std::unique_ptr<IAssetImporter> CreateTextureImporter()
{
    return std::make_unique<TextureImporter>();
}

} // namespace aether::assets::detail
