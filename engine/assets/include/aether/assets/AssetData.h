#pragma once

#include <aether/math/Quat.h>
#include <aether/math/Vec.h>
#include <aether/reflection/AssetRef.h>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What importers produce and the engine loads: the "artifacts" of the asset pipeline, plain CPU data with a
// compact binary encoding. They are stored in the import cache (Library/ImportCache) and, in milestone 10,
// packed into the player build. Nothing here depends on the renderer, so importing runs anywhere.
namespace aether::assets
{

enum class AssetType : u8
{
    Unknown,
    Texture,
    Mesh,
    Material,
    Model, // a glTF or FBX file: its node hierarchy, which refers to its meshes and materials
    Font,
    Audio,
    Scene,
};

std::string_view ToString(AssetType type);
std::optional<AssetType> AssetTypeFromString(std::string_view text);

// Textures
// ---------------------------------------------------------------------------------------------------------

enum class PixelFormat : u8
{
    Unknown,
    RGBA8,
    RGBA8_SRGB,
    RGBA16F,
    R8,
    BC1,
    BC1_SRGB,
    BC3,
    BC3_SRGB,
    BC4,
    BC5,
    BC6H_UF16,
    BC7,
    BC7_SRGB,
};

struct PixelFormatInfo
{
    std::string_view name;
    bool compressed = false; // 4x4 blocks
    u32 bytes = 0;           // per pixel, or per block when compressed
    bool srgb = false;
};

const PixelFormatInfo& GetPixelFormatInfo(PixelFormat format);
u32 GetRowPitch(PixelFormat format, u32 width);  // tightly packed bytes per row (of blocks)
u32 GetRowCount(PixelFormat format, u32 height); // rows (of blocks)

struct TextureMip
{
    u32 width = 0;
    u32 height = 0;
    u32 rowPitch = 0; // bytes per row (of blocks), tightly packed
    u64 offset = 0;   // into TextureData::pixels
    u64 size = 0;
};

struct TextureData
{
    u32 width = 0;
    u32 height = 0;
    PixelFormat format = PixelFormat::Unknown;
    std::vector<TextureMip> mips;
    std::vector<u8> pixels;

    // Appends a mip level (data tightly packed) after the existing ones.
    void AddMip(u32 mipWidth, u32 mipHeight, std::span<const u8> data);
    std::span<const u8> MipData(usize level) const
    {
        return {pixels.data() + mips[level].offset, static_cast<usize>(mips[level].size)};
    }
};

// Meshes
// ---------------------------------------------------------------------------------------------------------

// The same layout as render::MeshVertex (position, normal, uv): 32 bytes.
struct MeshVertex
{
    Vec3 position;
    Vec3 normal;
    Vec2 uv;
};
static_assert(sizeof(MeshVertex) == 32);

struct MeshData
{
    std::vector<MeshVertex> vertices;
    std::vector<u32> indices; // counter-clockwise triangles face outwards
    Vec3 boundsMin;
    Vec3 boundsMax;

    void ComputeBounds();
};

// Materials (metallic-roughness, the model glTF uses)
// ---------------------------------------------------------------------------------------------------------

enum class AlphaMode : u8
{
    Opaque,
    Mask,
    Blend,
};

struct MaterialData
{
    Vec4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f}; // linear
    f32 metallic = 0.0f;
    f32 roughness = 0.5f;
    Vec3 emissive;
    AlphaMode alphaMode = AlphaMode::Opaque;
    f32 alphaCutoff = 0.5f;
    bool doubleSided = false;
    // Texture assets (unset: none). Only the base colour is drawn so far; the others are kept for the
    // lighting work in milestone 8.
    AssetGuid baseColorTexture;
    AssetGuid metallicRoughnessTexture; // glTF packing: roughness in G, metallic in B
    AssetGuid normalTexture;
    AssetGuid occlusionTexture;
    AssetGuid emissiveTexture;
};

// Models
// ---------------------------------------------------------------------------------------------------------

// One mesh with its material, drawn at a node.
struct ModelPart
{
    AssetGuid mesh;
    AssetGuid material; // unset: the default material
};

struct ModelNode
{
    std::string name;
    i32 parent = -1; // index of the parent node; parents come before their children
    Vec3 position;
    Quat rotation;
    Vec3 scale = Vec3::One();
    std::vector<ModelPart> parts;
};

struct ModelData
{
    std::vector<ModelNode> nodes;
};

// Fonts (signed distance field atlases)
// ---------------------------------------------------------------------------------------------------------

struct FontGlyph
{
    u32 codepoint = 0;
    f32 advance = 0.0f; // pixels at FontData::pixelSize
    // The glyph's quad relative to the pen position on the baseline, +Y up, in pixels at pixelSize (includes
    // the SDF padding): left, bottom, right, top.
    Vec4 plane;
    // The quad in the atlas, in UVs with the origin at the top-left: u0, v0, u1, v1.
    Vec4 uv;
};

struct FontKerning
{
    u32 first = 0;
    u32 second = 0;
    f32 amount = 0.0f; // pixels at pixelSize, added to the advance of `first`
};

struct FontData
{
    f32 pixelSize = 0.0f; // the em size the atlas was rendered at
    f32 spread = 0.0f;    // distance in pixels from the edge to where the field saturates
    f32 ascent = 0.0f;
    f32 descent = 0.0f; // negative: below the baseline
    f32 lineGap = 0.0f;
    AssetGuid atlas;               // an R8 texture asset: 0.5 is on the outline, higher inside
    std::vector<FontGlyph> glyphs; // sorted by codepoint
    std::vector<FontKerning> kerning;

    const FontGlyph* FindGlyph(u32 codepoint) const;
};

// Audio
// ---------------------------------------------------------------------------------------------------------

enum class AudioCodec : u8
{
    Wav,
    Ogg,
    Mp3,
    Flac,
};

// The encoded file as it was, plus what playback needs to know up front. The audio system (milestone 7)
// decodes it with miniaudio, all at once or streamed while playing.
struct AudioData
{
    AudioCodec codec = AudioCodec::Wav;
    u32 channels = 0;
    u32 sampleRate = 0;
    u64 frameCount = 0;
    bool streaming = false; // decode while playing (music) instead of all at once on load
    std::vector<u8> encoded;

    f64 GetDurationSeconds() const
    {
        return sampleRate != 0 ? static_cast<f64>(frameCount) / static_cast<f64>(sampleRate) : 0.0;
    }
};

// Binary encoding. Each artifact starts with a small header naming its type and encoding version; Decode
// returns std::nullopt for anything else, so an old cache entry is re-imported rather than misread.
std::vector<u8> Encode(const TextureData& texture);
std::vector<u8> Encode(const MeshData& mesh);
std::vector<u8> Encode(const MaterialData& material);
std::vector<u8> Encode(const ModelData& model);
std::vector<u8> Encode(const FontData& font);
std::vector<u8> Encode(const AudioData& audio);

std::optional<TextureData> DecodeTexture(std::span<const u8> data);
std::optional<MeshData> DecodeMesh(std::span<const u8> data);
std::optional<MaterialData> DecodeMaterial(std::span<const u8> data);
std::optional<ModelData> DecodeModel(std::span<const u8> data);
std::optional<FontData> DecodeFont(std::span<const u8> data);
std::optional<AudioData> DecodeAudio(std::span<const u8> data);

// The type an encoded artifact holds (Unknown when it is not one).
AssetType PeekArtifactType(std::span<const u8> data);

} // namespace aether::assets
