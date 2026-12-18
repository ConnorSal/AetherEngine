#include "Binary.h"

#include <aether/assets/AssetData.h>

#include <algorithm>
#include <array>
#include <limits>

namespace aether::assets
{
namespace
{

using detail::BinaryReader;
using detail::BinaryWriter;

constexpr u32 kArtifactMagic = 0x31414541u; // "AEA1"

// Bump an artifact's version when its encoding changes; old cache entries then fail to decode and are
// imported again.
constexpr u16 kTextureVersion = 1;
constexpr u16 kMeshVersion = 1;
constexpr u16 kMaterialVersion = 1;
constexpr u16 kModelVersion = 1;
constexpr u16 kFontVersion = 1;
constexpr u16 kAudioVersion = 1;

constexpr std::array<std::string_view, 8> kTypeNames = {
    "Unknown", "Texture", "Mesh", "Material", "Model", "Font", "Audio", "Scene",
};

BinaryWriter Begin(AssetType type, u16 version)
{
    BinaryWriter writer;
    writer.Write(kArtifactMagic);
    writer.Write(static_cast<u8>(type));
    writer.Write(version);
    return writer;
}

// Checks the header; the reader is left at the payload.
bool Open(BinaryReader& reader, AssetType type, u16 version)
{
    return reader.Read<u32>() == kArtifactMagic && reader.Read<u8>() == static_cast<u8>(type) &&
           reader.Read<u16>() == version && reader.Ok();
}

template<typename T>
std::optional<T> Done(BinaryReader& reader, T value)
{
    if (!reader.Ok() || !reader.AtEnd())
    {
        return std::nullopt;
    }
    return value;
}

void WriteVec3(BinaryWriter& writer, Vec3 v)
{
    writer.Write(v.x);
    writer.Write(v.y);
    writer.Write(v.z);
}

Vec3 ReadVec3(BinaryReader& reader)
{
    Vec3 v;
    v.x = reader.Read<f32>();
    v.y = reader.Read<f32>();
    v.z = reader.Read<f32>();
    return v;
}

void WriteVec4(BinaryWriter& writer, Vec4 v)
{
    writer.Write(v.x);
    writer.Write(v.y);
    writer.Write(v.z);
    writer.Write(v.w);
}

Vec4 ReadVec4(BinaryReader& reader)
{
    Vec4 v;
    v.x = reader.Read<f32>();
    v.y = reader.Read<f32>();
    v.z = reader.Read<f32>();
    v.w = reader.Read<f32>();
    return v;
}

} // namespace

std::string_view ToString(AssetType type)
{
    const auto index = static_cast<usize>(type);
    return index < kTypeNames.size() ? kTypeNames[index] : "Unknown";
}

std::optional<AssetType> AssetTypeFromString(std::string_view text)
{
    for (usize i = 0; i < kTypeNames.size(); ++i)
    {
        if (kTypeNames[i] == text)
        {
            return static_cast<AssetType>(i);
        }
    }
    return std::nullopt;
}

const PixelFormatInfo& GetPixelFormatInfo(PixelFormat format)
{
    static constexpr std::array<PixelFormatInfo, 14> kInfos = {{
        {"Unknown", false, 0, false},
        {"RGBA8", false, 4, false},
        {"RGBA8 sRGB", false, 4, true},
        {"RGBA16F", false, 8, false},
        {"R8", false, 1, false},
        {"BC1", true, 8, false},
        {"BC1 sRGB", true, 8, true},
        {"BC3", true, 16, false},
        {"BC3 sRGB", true, 16, true},
        {"BC4", true, 8, false},
        {"BC5", true, 16, false},
        {"BC6H", true, 16, false},
        {"BC7", true, 16, false},
        {"BC7 sRGB", true, 16, true},
    }};
    const auto index = static_cast<usize>(format);
    return kInfos[index < kInfos.size() ? index : 0];
}

u32 GetRowPitch(PixelFormat format, u32 width)
{
    const PixelFormatInfo& info = GetPixelFormatInfo(format);
    return info.compressed ? std::max(1u, (width + 3) / 4) * info.bytes : width * info.bytes;
}

u32 GetRowCount(PixelFormat format, u32 height)
{
    return GetPixelFormatInfo(format).compressed ? std::max(1u, (height + 3) / 4) : height;
}

void TextureData::AddMip(u32 mipWidth, u32 mipHeight, std::span<const u8> data)
{
    TextureMip mip;
    mip.width = mipWidth;
    mip.height = mipHeight;
    mip.rowPitch = GetRowPitch(format, mipWidth);
    mip.offset = pixels.size();
    mip.size = data.size();
    pixels.insert(pixels.end(), data.begin(), data.end());
    mips.push_back(mip);
}

void MeshData::ComputeBounds()
{
    if (vertices.empty())
    {
        boundsMin = boundsMax = Vec3::Zero();
        return;
    }
    constexpr f32 kMax = std::numeric_limits<f32>::max();
    boundsMin = {kMax, kMax, kMax};
    boundsMax = {-kMax, -kMax, -kMax};
    for (const MeshVertex& vertex : vertices)
    {
        boundsMin = {std::min(boundsMin.x, vertex.position.x), std::min(boundsMin.y, vertex.position.y),
                     std::min(boundsMin.z, vertex.position.z)};
        boundsMax = {std::max(boundsMax.x, vertex.position.x), std::max(boundsMax.y, vertex.position.y),
                     std::max(boundsMax.z, vertex.position.z)};
    }
}

const FontGlyph* FontData::FindGlyph(u32 codepoint) const
{
    const auto it = std::lower_bound(glyphs.begin(), glyphs.end(), codepoint,
                                     [](const FontGlyph& glyph, u32 value) { return glyph.codepoint < value; });
    return it != glyphs.end() && it->codepoint == codepoint ? &*it : nullptr;
}

AssetType PeekArtifactType(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (reader.Read<u32>() != kArtifactMagic)
    {
        return AssetType::Unknown;
    }
    const u8 type = reader.Read<u8>();
    return reader.Ok() && type < kTypeNames.size() ? static_cast<AssetType>(type) : AssetType::Unknown;
}

// Texture
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const TextureData& texture)
{
    BinaryWriter writer = Begin(AssetType::Texture, kTextureVersion);
    writer.Write(texture.width);
    writer.Write(texture.height);
    writer.Write(static_cast<u8>(texture.format));
    writer.Write(static_cast<u64>(texture.mips.size()));
    for (const TextureMip& mip : texture.mips)
    {
        writer.Write(mip.width);
        writer.Write(mip.height);
        writer.Write(mip.rowPitch);
        writer.Write(mip.offset);
        writer.Write(mip.size);
    }
    writer.WriteBytes(texture.pixels);
    return std::move(writer.Bytes());
}

std::optional<TextureData> DecodeTexture(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Texture, kTextureVersion))
    {
        return std::nullopt;
    }
    TextureData texture;
    texture.width = reader.Read<u32>();
    texture.height = reader.Read<u32>();
    texture.format = static_cast<PixelFormat>(reader.Read<u8>());
    const u64 mipCount = reader.ReadCount(28);
    for (u64 i = 0; i < mipCount; ++i)
    {
        TextureMip mip;
        mip.width = reader.Read<u32>();
        mip.height = reader.Read<u32>();
        mip.rowPitch = reader.Read<u32>();
        mip.offset = reader.Read<u64>();
        mip.size = reader.Read<u64>();
        texture.mips.push_back(mip);
    }
    const std::span<const u8> pixels = reader.ReadBytes();
    texture.pixels.assign(pixels.begin(), pixels.end());
    for (const TextureMip& mip : texture.mips)
    {
        if (mip.offset + mip.size > texture.pixels.size() ||
            mip.size < static_cast<u64>(mip.rowPitch) * GetRowCount(texture.format, mip.height))
        {
            return std::nullopt;
        }
    }
    if (texture.mips.empty() || GetPixelFormatInfo(texture.format).bytes == 0)
    {
        return std::nullopt;
    }
    return Done(reader, std::move(texture));
}

// Mesh
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const MeshData& mesh)
{
    BinaryWriter writer = Begin(AssetType::Mesh, kMeshVersion);
    writer.WriteArray(mesh.vertices);
    writer.WriteArray(mesh.indices);
    WriteVec3(writer, mesh.boundsMin);
    WriteVec3(writer, mesh.boundsMax);
    return std::move(writer.Bytes());
}

std::optional<MeshData> DecodeMesh(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Mesh, kMeshVersion))
    {
        return std::nullopt;
    }
    MeshData mesh;
    reader.ReadArray(mesh.vertices);
    reader.ReadArray(mesh.indices);
    mesh.boundsMin = ReadVec3(reader);
    mesh.boundsMax = ReadVec3(reader);
    for (const u32 index : mesh.indices)
    {
        if (index >= mesh.vertices.size())
        {
            return std::nullopt;
        }
    }
    return Done(reader, std::move(mesh));
}

// Material
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const MaterialData& material)
{
    BinaryWriter writer = Begin(AssetType::Material, kMaterialVersion);
    WriteVec4(writer, material.baseColor);
    writer.Write(material.metallic);
    writer.Write(material.roughness);
    WriteVec3(writer, material.emissive);
    writer.Write(static_cast<u8>(material.alphaMode));
    writer.Write(material.alphaCutoff);
    writer.Write(static_cast<u8>(material.doubleSided ? 1 : 0));
    writer.WriteGuid(material.baseColorTexture);
    writer.WriteGuid(material.metallicRoughnessTexture);
    writer.WriteGuid(material.normalTexture);
    writer.WriteGuid(material.occlusionTexture);
    writer.WriteGuid(material.emissiveTexture);
    return std::move(writer.Bytes());
}

std::optional<MaterialData> DecodeMaterial(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Material, kMaterialVersion))
    {
        return std::nullopt;
    }
    MaterialData material;
    material.baseColor = ReadVec4(reader);
    material.metallic = reader.Read<f32>();
    material.roughness = reader.Read<f32>();
    material.emissive = ReadVec3(reader);
    material.alphaMode = static_cast<AlphaMode>(std::min<u8>(reader.Read<u8>(), 2));
    material.alphaCutoff = reader.Read<f32>();
    material.doubleSided = reader.Read<u8>() != 0;
    material.baseColorTexture = reader.ReadGuid();
    material.metallicRoughnessTexture = reader.ReadGuid();
    material.normalTexture = reader.ReadGuid();
    material.occlusionTexture = reader.ReadGuid();
    material.emissiveTexture = reader.ReadGuid();
    return Done(reader, material);
}

// Model
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const ModelData& model)
{
    BinaryWriter writer = Begin(AssetType::Model, kModelVersion);
    writer.Write(static_cast<u64>(model.nodes.size()));
    for (const ModelNode& node : model.nodes)
    {
        writer.WriteString(node.name);
        writer.Write(node.parent);
        WriteVec3(writer, node.position);
        writer.Write(node.rotation.x);
        writer.Write(node.rotation.y);
        writer.Write(node.rotation.z);
        writer.Write(node.rotation.w);
        WriteVec3(writer, node.scale);
        writer.Write(static_cast<u64>(node.parts.size()));
        for (const ModelPart& part : node.parts)
        {
            writer.WriteGuid(part.mesh);
            writer.WriteGuid(part.material);
        }
    }
    return std::move(writer.Bytes());
}

std::optional<ModelData> DecodeModel(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Model, kModelVersion))
    {
        return std::nullopt;
    }
    ModelData model;
    const u64 nodeCount = reader.ReadCount(60);
    for (u64 i = 0; i < nodeCount && reader.Ok(); ++i)
    {
        ModelNode node;
        node.name = reader.ReadString();
        node.parent = reader.Read<i32>();
        node.position = ReadVec3(reader);
        node.rotation.x = reader.Read<f32>();
        node.rotation.y = reader.Read<f32>();
        node.rotation.z = reader.Read<f32>();
        node.rotation.w = reader.Read<f32>();
        node.scale = ReadVec3(reader);
        const u64 partCount = reader.ReadCount(32);
        for (u64 p = 0; p < partCount; ++p)
        {
            ModelPart part;
            part.mesh = reader.ReadGuid();
            part.material = reader.ReadGuid();
            node.parts.push_back(part);
        }
        if (node.parent >= static_cast<i32>(i))
        {
            return std::nullopt; // parents must come first
        }
        model.nodes.push_back(std::move(node));
    }
    return Done(reader, std::move(model));
}

// Font
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const FontData& font)
{
    BinaryWriter writer = Begin(AssetType::Font, kFontVersion);
    writer.Write(font.pixelSize);
    writer.Write(font.spread);
    writer.Write(font.ascent);
    writer.Write(font.descent);
    writer.Write(font.lineGap);
    writer.WriteGuid(font.atlas);
    writer.WriteArray(font.glyphs);
    writer.WriteArray(font.kerning);
    return std::move(writer.Bytes());
}

std::optional<FontData> DecodeFont(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Font, kFontVersion))
    {
        return std::nullopt;
    }
    FontData font;
    font.pixelSize = reader.Read<f32>();
    font.spread = reader.Read<f32>();
    font.ascent = reader.Read<f32>();
    font.descent = reader.Read<f32>();
    font.lineGap = reader.Read<f32>();
    font.atlas = reader.ReadGuid();
    reader.ReadArray(font.glyphs);
    reader.ReadArray(font.kerning);
    return Done(reader, std::move(font));
}

// Audio
// ---------------------------------------------------------------------------------------------------------

std::vector<u8> Encode(const AudioData& audio)
{
    BinaryWriter writer = Begin(AssetType::Audio, kAudioVersion);
    writer.Write(static_cast<u8>(audio.codec));
    writer.Write(audio.channels);
    writer.Write(audio.sampleRate);
    writer.Write(audio.frameCount);
    writer.Write(static_cast<u8>(audio.streaming ? 1 : 0));
    writer.WriteBytes(audio.encoded);
    return std::move(writer.Bytes());
}

std::optional<AudioData> DecodeAudio(std::span<const u8> data)
{
    BinaryReader reader(data);
    if (!Open(reader, AssetType::Audio, kAudioVersion))
    {
        return std::nullopt;
    }
    AudioData audio;
    audio.codec = static_cast<AudioCodec>(std::min<u8>(reader.Read<u8>(), 3));
    audio.channels = reader.Read<u32>();
    audio.sampleRate = reader.Read<u32>();
    audio.frameCount = reader.Read<u64>();
    audio.streaming = reader.Read<u8>() != 0;
    const std::span<const u8> encoded = reader.ReadBytes();
    audio.encoded.assign(encoded.begin(), encoded.end());
    return Done(reader, std::move(audio));
}

} // namespace aether::assets
