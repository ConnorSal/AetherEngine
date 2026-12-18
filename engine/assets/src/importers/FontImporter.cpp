#include "Importers.h"
#include <stb_rect_pack.h>
#include <stb_truetype.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <set>

// TrueType and OpenType fonts (stb_truetype, which reads both TrueType and CFF outlines) turned into a
// single-channel signed distance field atlas: the "atlas" texture asset plus the glyph metrics in the Font
// asset. The UI's SDF text (milestone 9) draws from them at any size.
namespace aether::assets::detail
{
namespace
{

constexpr std::array<std::string_view, 2> kFontExtensions = {"ttf", "otf"};

// UTF-8 to code points; invalid bytes are skipped.
void AppendCodepoints(std::string_view text, std::set<u32>& out)
{
    for (usize i = 0; i < text.size();)
    {
        const u8 lead = static_cast<u8>(text[i]);
        u32 codepoint = 0;
        usize length = 1;
        if (lead < 0x80)
        {
            codepoint = lead;
        }
        else if ((lead & 0xE0) == 0xC0)
        {
            codepoint = lead & 0x1Fu;
            length = 2;
        }
        else if ((lead & 0xF0) == 0xE0)
        {
            codepoint = lead & 0x0Fu;
            length = 3;
        }
        else if ((lead & 0xF8) == 0xF0)
        {
            codepoint = lead & 0x07u;
            length = 4;
        }
        else
        {
            ++i;
            continue;
        }
        if (i + length > text.size())
        {
            break;
        }
        for (usize k = 1; k < length; ++k)
        {
            codepoint = (codepoint << 6) | (static_cast<u8>(text[i + k]) & 0x3Fu);
        }
        out.insert(codepoint);
        i += length;
    }
}

class FontImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Font"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override { return kFontExtensions; }
    AssetType GetMainType() const override { return AssetType::Font; }
    const refl::TypeInfo* GetSettingsType() const override
    {
        return refl::TypeRegistry::Global().Get<FontImportSettings>();
    }

    bool Import(ImportContext& context) const override
    {
        const auto& settings = context.GetSettings<FontImportSettings>();
        const std::span<const u8> source = context.GetSource();
        const int offset = stbtt_GetFontOffsetForIndex(source.data(), 0);
        stbtt_fontinfo font{};
        if (offset < 0 || !stbtt_InitFont(&font, source.data(), offset))
        {
            context.Fail("not a TrueType or OpenType font");
            return false;
        }

        std::set<u32> codepoints;
        for (u32 c = 0x20; c <= 0x7E; ++c)
        {
            codepoints.insert(c);
        }
        if (settings.characters == FontCharacters::Latin1)
        {
            for (u32 c = 0xA0; c <= 0xFF; ++c)
            {
                codepoints.insert(c);
            }
        }
        else if (settings.characters == FontCharacters::Custom)
        {
            AppendCodepoints(settings.customCharacters, codepoints);
        }

        const f32 pixelSize = std::clamp(settings.pixelSize, 4.0f, 512.0f);
        const f32 spread = std::clamp(settings.spread, 1.0f, 64.0f);
        const int padding = static_cast<int>(std::ceil(spread));
        const f32 scale = stbtt_ScaleForMappingEmToPixels(&font, pixelSize);
        // Distances: 128 on the outline, one step of 128/spread per pixel.
        constexpr u8 kOnEdge = 128;
        const f32 distanceScale = 128.0f / spread;

        FontData data;
        data.pixelSize = pixelSize;
        data.spread = spread;
        int ascent = 0;
        int descent = 0;
        int lineGap = 0;
        stbtt_GetFontVMetrics(&font, &ascent, &descent, &lineGap);
        data.ascent = ascent * scale;
        data.descent = descent * scale;
        data.lineGap = lineGap * scale;

        struct Bitmap
        {
            u32 codepoint = 0;
            int glyph = 0;
            int width = 0;
            int height = 0;
            int xOffset = 0;
            int yOffset = 0;
            unsigned char* pixels = nullptr;
        };
        std::vector<Bitmap> bitmaps;
        std::vector<u32> missing;
        for (const u32 codepoint : codepoints)
        {
            const int glyph = stbtt_FindGlyphIndex(&font, static_cast<int>(codepoint));
            if (glyph == 0 && codepoint != 0x20)
            {
                missing.push_back(codepoint);
                continue;
            }
            Bitmap bitmap;
            bitmap.codepoint = codepoint;
            bitmap.glyph = glyph;
            bitmap.pixels =
                stbtt_GetGlyphSDF(&font, scale, glyph, padding, kOnEdge, distanceScale, &bitmap.width,
                                  &bitmap.height, &bitmap.xOffset, &bitmap.yOffset);
            bitmaps.push_back(bitmap);
        }
        if (!missing.empty())
        {
            context.Warn(
                std::format("the font has no glyph for {} of the requested characters (first: U+{:04X})",
                            missing.size(), missing.front()));
        }

        // Pack into the smallest power-of-two atlas that fits.
        std::vector<stbrp_rect> rects(bitmaps.size());
        for (usize i = 0; i < bitmaps.size(); ++i)
        {
            rects[i].id = static_cast<int>(i);
            rects[i].w = bitmaps[i].pixels ? bitmaps[i].width + 1 : 0; // one pixel between glyphs
            rects[i].h = bitmaps[i].pixels ? bitmaps[i].height + 1 : 0;
        }
        const u32 maxSize = std::clamp(settings.maxAtlasSize, 64u, 8192u);
        u32 atlasWidth = 128;
        u32 atlasHeight = 128;
        bool packed = false;
        std::vector<stbrp_node> nodes;
        while (!packed)
        {
            nodes.assign(atlasWidth, {});
            stbrp_context packer{};
            stbrp_init_target(&packer, static_cast<int>(atlasWidth), static_cast<int>(atlasHeight),
                              nodes.data(), static_cast<int>(nodes.size()));
            packed = stbrp_pack_rects(&packer, rects.data(), static_cast<int>(rects.size())) != 0;
            if (!packed)
            {
                if (atlasWidth >= maxSize && atlasHeight >= maxSize)
                {
                    break;
                }
                (atlasWidth <= atlasHeight ? atlasWidth : atlasHeight) *= 2;
            }
        }
        if (!packed)
        {
            for (Bitmap& bitmap : bitmaps)
            {
                stbtt_FreeSDF(bitmap.pixels, nullptr);
            }
            context.Fail(
                std::format("the glyphs do not fit a {0}x{0} atlas: lower the pixel size or raise the "
                            "maximum atlas size",
                            maxSize));
            return false;
        }

        TextureData atlas;
        atlas.format = PixelFormat::R8;
        atlas.width = atlasWidth;
        atlas.height = atlasHeight;
        std::vector<u8> pixels(static_cast<usize>(atlasWidth) * atlasHeight, 0);
        for (usize i = 0; i < bitmaps.size(); ++i)
        {
            Bitmap& bitmap = bitmaps[i];
            const stbrp_rect& rect = rects[i];
            int advance = 0;
            int leftBearing = 0;
            stbtt_GetGlyphHMetrics(&font, bitmap.glyph, &advance, &leftBearing);
            FontGlyph glyph;
            glyph.codepoint = bitmap.codepoint;
            glyph.advance = advance * scale;
            if (bitmap.pixels)
            {
                for (int y = 0; y < bitmap.height; ++y)
                {
                    std::copy_n(bitmap.pixels + static_cast<usize>(y) * bitmap.width, bitmap.width,
                                pixels.data() + static_cast<usize>(rect.y + y) * atlasWidth + rect.x);
                }
                // stb_truetype's offsets have +Y down from the baseline; the engine's quads have +Y up.
                glyph.plane = {
                    static_cast<f32>(bitmap.xOffset), static_cast<f32>(-(bitmap.yOffset + bitmap.height)),
                    static_cast<f32>(bitmap.xOffset + bitmap.width), static_cast<f32>(-bitmap.yOffset)};
                glyph.uv = {static_cast<f32>(rect.x) / atlasWidth, static_cast<f32>(rect.y) / atlasHeight,
                            static_cast<f32>(rect.x + bitmap.width) / atlasWidth,
                            static_cast<f32>(rect.y + bitmap.height) / atlasHeight};
                stbtt_FreeSDF(bitmap.pixels, nullptr);
                bitmap.pixels = nullptr;
            }
            data.glyphs.push_back(glyph);
        }
        atlas.AddMip(atlasWidth, atlasHeight, pixels);

        // Kerning between every pair of imported glyphs that has any.
        for (const Bitmap& first : bitmaps)
        {
            for (const Bitmap& second : bitmaps)
            {
                const int kern = stbtt_GetGlyphKernAdvance(&font, first.glyph, second.glyph);
                if (kern != 0)
                {
                    data.kerning.push_back({first.codepoint, second.codepoint, kern * scale});
                }
            }
        }

        data.atlas = context.AddAsset("atlas", AssetType::Texture, Encode(atlas));
        context.AddAsset("", AssetType::Font, Encode(data));
        return true;
    }
};

} // namespace

std::unique_ptr<IAssetImporter> CreateFontImporter()
{
    return std::make_unique<FontImporter>();
}

} // namespace aether::assets::detail
