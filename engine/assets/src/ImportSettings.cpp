#include <aether/assets/ImportSettings.h>

#include <mutex>
#include <new>
#include <utility>

namespace aether::assets
{

void RegisterImportSettingsTypes()
{
    static std::once_flag once;
    std::call_once(
        once,
        []
        {
            refl::TypeRegistry& types = refl::TypeRegistry::Global();

            types.Enum<TextureType>("TextureType")
                .Value("Color", TextureType::Color)
                .Value("NormalMap", TextureType::NormalMap)
                .Value("Linear", TextureType::Linear)
                .Value("SingleChannel", TextureType::SingleChannel)
                .Value("Hdr", TextureType::Hdr);
            types.Enum<TextureCompression>("TextureCompression")
                .Value("Compressed", TextureCompression::Compressed)
                .Value("Uncompressed", TextureCompression::Uncompressed);
            types.Enum<CompressionQuality>("CompressionQuality")
                .Value("Fast", CompressionQuality::Fast)
                .Value("High", CompressionQuality::High);
            types.Enum<FontCharacters>("FontCharacters")
                .Value("Ascii", FontCharacters::Ascii)
                .Value("Latin1", FontCharacters::Latin1)
                .Value("Custom", FontCharacters::Custom);

            types.Struct<TextureImportSettings>()
                .Field("type", &TextureImportSettings::type)
                .Tooltip("Colour: BC7 sRGB. Normal map: BC5. Linear: BC7. Single channel: BC4. HDR: BC6H")
                .Field("compression", &TextureImportSettings::compression)
                .Field("quality", &TextureImportSettings::quality)
                .Tooltip("BC7 compression effort. High is much slower")
                .Field("generateMips", &TextureImportSettings::generateMips)
                .Field("maxSize", &TextureImportSettings::maxSize)
                .Tooltip("Larger textures are scaled down so their longest side fits")
                .Field("flipVertically", &TextureImportSettings::flipVertically);

            types.Struct<ModelImportSettings>()
                .Field("scale", &ModelImportSettings::scale)
                .Range(0.0001f, 10000.0f)
                .Field("importMaterials", &ModelImportSettings::importMaterials)
                .Field("generateNormals", &ModelImportSettings::generateNormals)
                .Tooltip("For meshes without normals: smooth normals computed from the triangles");

            types.Struct<FontImportSettings>()
                .Field("pixelSize", &FontImportSettings::pixelSize)
                .Range(8.0f, 256.0f)
                .Tooltip("The em size the distance field is rendered at")
                .Field("spread", &FontImportSettings::spread)
                .Range(1.0f, 32.0f)
                .Tooltip("Pixels of distance stored on each side of the outline")
                .Field("characters", &FontImportSettings::characters)
                .Field("customCharacters", &FontImportSettings::customCharacters)
                .Tooltip("With Custom: these characters, in addition to ASCII")
                .Field("maxAtlasSize", &FontImportSettings::maxAtlasSize);

            types.Struct<AudioImportSettings>()
                .Field("streaming", &AudioImportSettings::streaming)
                .Tooltip("Decode while playing (long music) instead of all at once when loaded");
        });
}

ReflectedObject::ReflectedObject(const refl::TypeInfo* type)
    : m_type(type)
{
    if (m_type)
    {
        m_data = ::operator new(m_type->size, std::align_val_t(std::max<u32>(m_type->alignment, 1)));
        m_type->Construct(m_data);
    }
}

ReflectedObject::~ReflectedObject()
{
    Release();
}

void ReflectedObject::Release()
{
    if (m_data)
    {
        m_type->Destruct(m_data);
        ::operator delete(m_data, std::align_val_t(std::max<u32>(m_type->alignment, 1)));
        m_data = nullptr;
    }
    m_type = nullptr;
}

ReflectedObject::ReflectedObject(const ReflectedObject& other)
    : ReflectedObject(other.m_type)
{
    if (m_data)
    {
        m_type->Copy(m_data, other.m_data);
    }
}

ReflectedObject& ReflectedObject::operator=(const ReflectedObject& other)
{
    if (this != &other)
    {
        ReflectedObject copy(other);
        *this = std::move(copy);
    }
    return *this;
}

ReflectedObject::ReflectedObject(ReflectedObject&& other) noexcept
    : m_type(std::exchange(other.m_type, nullptr))
    , m_data(std::exchange(other.m_data, nullptr))
{
}

ReflectedObject& ReflectedObject::operator=(ReflectedObject&& other) noexcept
{
    if (this != &other)
    {
        Release();
        m_type = std::exchange(other.m_type, nullptr);
        m_data = std::exchange(other.m_data, nullptr);
    }
    return *this;
}

} // namespace aether::assets
