#pragma once

#include <aether/reflection/TypeInfo.h>

#include <memory>
#include <string>

// The import settings of each importer. They are reflected types, so `.meta` files store them with the same
// serializer as scenes and the editor's Inspector edits them with the same widgets as components.
namespace aether::assets
{

enum class TextureType : u8
{
    Color,         // sRGB colour (albedo, sprites, UI): BC7 sRGB
    NormalMap,     // tangent-space normals: BC5 (X and Y; Z is rebuilt in the shader)
    Linear,        // non-colour data (metallic-roughness, occlusion, masks with colour): BC7
    SingleChannel, // one channel of data (height, a mask): BC4
    Hdr,           // high dynamic range (.hdr skies and lightmaps): BC6H
};

enum class TextureCompression : u8
{
    Compressed,   // the BC format for the texture type
    Uncompressed, // RGBA8 / RGBA16F / R8, for pixel art or when exact colours matter
};

enum class CompressionQuality : u8
{
    Fast, // BC7 mode 6 only: about as good for most textures, many times faster
    High, // every BC7 mode: best quality, slow on large textures
};

struct TextureImportSettings
{
    AE_REFLECT_TYPE(TextureImportSettings);

    TextureType type = TextureType::Color;
    TextureCompression compression = TextureCompression::Compressed;
    CompressionQuality quality = CompressionQuality::Fast;
    bool generateMips = true;
    u32 maxSize = 4096; // larger textures are scaled down to fit
    bool flipVertically = false;
};

struct ModelImportSettings
{
    AE_REFLECT_TYPE(ModelImportSettings);

    f32 scale = 1.0f; // multiplies positions (FBX files are converted to metres first)
    bool importMaterials = true;
    bool generateNormals = true; // for meshes that have none: smooth normals from the triangles
};

enum class FontCharacters : u8
{
    Ascii,  // U+0020 to U+007E
    Latin1, // ASCII plus U+00A0 to U+00FF
    Custom, // the characters in `customCharacters` (plus ASCII)
};

struct FontImportSettings
{
    AE_REFLECT_TYPE(FontImportSettings);

    f32 pixelSize = 48.0f; // the em size the distance field is rendered at
    f32 spread = 6.0f;     // pixels of distance stored on each side of the outline
    FontCharacters characters = FontCharacters::Latin1;
    std::string customCharacters;
    u32 maxAtlasSize = 2048;
};

struct AudioImportSettings
{
    AE_REFLECT_TYPE(AudioImportSettings);

    bool streaming = false; // decode while playing (long music) instead of all at once when loaded
};

// Registers the settings types and their enums with the global type registry. Safe to call more than once.
void RegisterImportSettingsTypes();

// An instance of a reflected type known only at run time (the settings of whichever importer an asset uses).
class ReflectedObject
{
public:
    ReflectedObject() = default;
    explicit ReflectedObject(const refl::TypeInfo* type);
    ~ReflectedObject();
    ReflectedObject(const ReflectedObject& other);
    ReflectedObject& operator=(const ReflectedObject& other);
    ReflectedObject(ReflectedObject&& other) noexcept;
    ReflectedObject& operator=(ReflectedObject&& other) noexcept;

    const refl::TypeInfo* GetType() const { return m_type; }
    void* Get() { return m_data; }
    const void* Get() const { return m_data; }
    explicit operator bool() const { return m_data != nullptr; }

    template<refl::Reflected T>
    T* As()
    {
        return m_type && m_type->id == refl::TypeIdOf<T>() ? static_cast<T*>(m_data) : nullptr;
    }
    template<refl::Reflected T>
    const T* As() const
    {
        return m_type && m_type->id == refl::TypeIdOf<T>() ? static_cast<const T*>(m_data) : nullptr;
    }

private:
    void Release();

    const refl::TypeInfo* m_type = nullptr;
    void* m_data = nullptr;
};

} // namespace aether::assets
