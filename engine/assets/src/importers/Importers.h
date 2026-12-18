#pragma once

#include <aether/assets/Importer.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

// The built-in importers and what they share. Private to the assets module.
namespace aether::assets::detail
{

std::unique_ptr<IAssetImporter> CreateTextureImporter();
std::unique_ptr<IAssetImporter> CreateGltfImporter();
std::unique_ptr<IAssetImporter> CreateFbxImporter();
std::unique_ptr<IAssetImporter> CreateFontImporter();
std::unique_ptr<IAssetImporter> CreateAudioImporter();
std::unique_ptr<IAssetImporter> CreateSceneImporter();

// Pixels decoded from an image file: 8-bit RGBA, or 32-bit float RGBA for HDR files.
struct Image
{
    u32 width = 0;
    u32 height = 0;
    bool isFloat = false;
    std::vector<u8> rgba8;
    std::vector<f32> rgba32f;
};

// Decodes PNG, JPG, TGA, BMP and HDR files (stb_image). Returns false with `error` set.
bool DecodeImage(std::span<const u8> file, Image& image, std::string& error);

// Turns decoded pixels into a texture artifact: scale to fit maxSize, mip maps, then the format for the
// texture type (BC compression unless Uncompressed). Warnings go to `context`.
bool BuildTexture(Image image, const TextureImportSettings& settings, ImportContext& context,
                  TextureData& texture);

// Block compression of one mip level. `pixels` is RGBA8 (or RGBA32F for BC6H), rows tightly packed.
// Returns false with `error` when the format can't be produced (then the texture is stored uncompressed).
bool CompressBlocks(PixelFormat format, u32 width, u32 height, const void* pixels, CompressionQuality quality,
                    jobs::JobSystem* jobs, std::vector<u8>& out, std::string& error);
// False when this build has no block compressor (non-Windows portability builds).
bool HasBlockCompressor();

// Smooth normals from the triangles, for meshes that have none.
void GenerateNormals(MeshData& mesh);
// Merges identical vertices of an unindexed triangle list into an indexed mesh.
void WeldVertices(const std::vector<MeshVertex>& corners, MeshData& mesh);

// Hands out unique names: "mesh/Body", then "mesh/Body#2".
class UniqueNames
{
public:
    std::string Make(std::string_view name);

private:
    std::unordered_set<std::string> m_used;
};

// "Textures/My%20Wall.png" -> "Textures/My Wall.png"; backslashes become '/'.
std::string DecodeUri(std::string_view uri);

} // namespace aether::assets::detail
