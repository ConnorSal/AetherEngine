#include <aether/math/Mat4.h>

#include "Importers.h"
#include <cgltf.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <format>
#include <unordered_map>

// glTF 2.0 (.gltf with .bin buffers, or .glb) through cgltf. Each mesh primitive becomes a Mesh asset, each
// material a Material asset and each embedded image a Texture asset; the node hierarchy becomes the Model.
// glTF is right-handed with +Y up like the engine, so nothing is flipped.
namespace aether::assets::detail
{
namespace
{

constexpr std::array<std::string_view, 2> kGltfExtensions = {"gltf", "glb"};

struct CgltfData
{
    cgltf_data* data = nullptr;
    ~CgltfData()
    {
        if (data)
        {
            cgltf_free(data);
        }
    }
};

std::string_view ToView(const char* text)
{
    return text ? std::string_view(text) : std::string_view();
}

bool IsDataUri(std::string_view uri)
{
    return uri.starts_with("data:");
}

// Decodes a "data:...;base64,..." URI. cgltf allocates the result; free it with std::free.
void* DecodeDataUri(std::string_view uri, usize& size)
{
    const usize comma = uri.find(',');
    if (comma == std::string_view::npos || uri.substr(0, comma).find(";base64") == std::string_view::npos)
    {
        return nullptr;
    }
    const std::string base64(uri.substr(comma + 1));
    usize padding = 0;
    if (!base64.empty() && base64.back() == '=')
    {
        ++padding;
        if (base64.size() > 1 && base64[base64.size() - 2] == '=')
        {
            ++padding;
        }
    }
    size = base64.size() / 4 * 3 - padding;
    cgltf_options options{};
    void* out = nullptr;
    if (cgltf_load_buffer_base64(&options, size, base64.c_str(), &out) != cgltf_result_success)
    {
        return nullptr;
    }
    return out;
}

// Loads every buffer: the GLB binary chunk, data URIs and .bin files next to the .gltf.
bool LoadBuffers(cgltf_data* data, const fs::Path& folder, std::string& error)
{
    for (cgltf_size i = 0; i < data->buffers_count; ++i)
    {
        cgltf_buffer& buffer = data->buffers[i];
        if (buffer.data)
        {
            continue;
        }
        const std::string_view uri = ToView(buffer.uri);
        if (uri.empty())
        {
            if (i == 0 && data->bin && data->bin_size >= buffer.size)
            {
                buffer.data = const_cast<void*>(data->bin);
                buffer.data_free_method = cgltf_data_free_method_none;
                continue;
            }
            error = std::format("buffer {} has no data", i);
            return false;
        }
        if (IsDataUri(uri))
        {
            usize size = 0;
            buffer.data = DecodeDataUri(uri, size);
            if (!buffer.data || size < buffer.size)
            {
                error = std::format("buffer {}: bad data URI", i);
                return false;
            }
            buffer.data_free_method = cgltf_data_free_method_memory_free;
            continue;
        }
        const fs::Path path =
            folder / fs::Path(std::u8string(reinterpret_cast<const char8_t*>(DecodeUri(uri).c_str())));
        const std::optional<std::vector<u8>> bytes = fs::ReadBinary(path);
        if (!bytes || bytes->size() < buffer.size)
        {
            error = std::format("could not read the buffer file '{}'", DecodeUri(uri));
            return false;
        }
        void* copy = std::malloc(bytes->size());
        std::memcpy(copy, bytes->data(), bytes->size());
        buffer.data = copy;
        buffer.data_free_method = cgltf_data_free_method_memory_free;
    }
    return true;
}

bool Parse(std::span<const u8> source, CgltfData& parsed, std::string& error)
{
    cgltf_options options{};
    const cgltf_result result = cgltf_parse(&options, source.data(), source.size(), &parsed.data);
    if (result != cgltf_result_success)
    {
        error = std::format("not a valid glTF file (cgltf error {})", static_cast<int>(result));
        return false;
    }
    return true;
}

// How a material uses an image decides how the image is compressed.
TextureType UsageOf(const cgltf_data* data, const cgltf_image* image)
{
    const auto uses = [&](const cgltf_texture_view& view)
    { return view.texture && view.texture->image == image; };
    for (cgltf_size i = 0; i < data->materials_count; ++i)
    {
        const cgltf_material& material = data->materials[i];
        if (uses(material.normal_texture))
        {
            return TextureType::NormalMap;
        }
        if (uses(material.pbr_metallic_roughness.metallic_roughness_texture) ||
            uses(material.occlusion_texture))
        {
            return TextureType::Linear;
        }
    }
    return TextureType::Color;
}

class GltfImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Gltf"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override { return kGltfExtensions; }
    AssetType GetMainType() const override { return AssetType::Model; }
    const refl::TypeInfo* GetSettingsType() const override
    {
        return refl::TypeRegistry::Global().Get<ModelImportSettings>();
    }

    ImportDependencies GetDependencies(std::span<const u8> source,
                                       const fs::Path& /*sourcePath*/) const override
    {
        ImportDependencies dependencies;
        CgltfData parsed;
        std::string error;
        if (!Parse(source, parsed, error))
        {
            return dependencies;
        }
        for (cgltf_size i = 0; i < parsed.data->buffers_count; ++i)
        {
            const std::string_view uri = ToView(parsed.data->buffers[i].uri);
            if (!uri.empty() && !IsDataUri(uri))
            {
                dependencies.files.push_back(DecodeUri(uri));
            }
        }
        for (cgltf_size i = 0; i < parsed.data->images_count; ++i)
        {
            const std::string_view uri = ToView(parsed.data->images[i].uri);
            if (!uri.empty() && !IsDataUri(uri))
            {
                dependencies.assets.push_back(DecodeUri(uri));
            }
        }
        return dependencies;
    }

    bool Import(ImportContext& context) const override
    {
        const auto& settings = context.GetSettings<ModelImportSettings>();
        CgltfData parsed;
        std::string error;
        if (!Parse(context.GetSource(), parsed, error) ||
            !LoadBuffers(parsed.data, context.GetSourcePath().parent_path(), error))
        {
            context.Fail(error);
            return false;
        }
        cgltf_data* data = parsed.data;
        if (cgltf_validate(data) != cgltf_result_success)
        {
            context.Fail("the glTF file is not valid (cgltf_validate failed)");
            return false;
        }
        for (cgltf_size i = 0; i < data->extensions_required_count; ++i)
        {
            context.Warn(std::format("the file requires the extension {}, which is not supported",
                                     ToView(data->extensions_required[i])));
        }

        UniqueNames names;

        // Images: embedded ones become texture assets of this file, external ones are the assets of their
        // files.
        std::vector<AssetGuid> imageGuids(data->images_count);
        for (cgltf_size i = 0; i < data->images_count; ++i)
        {
            const cgltf_image& image = data->images[i];
            const std::string_view uri = ToView(image.uri);
            if (!uri.empty() && !IsDataUri(uri))
            {
                imageGuids[i] = context.ResolvePath(DecodeUri(uri));
                if (!imageGuids[i])
                {
                    context.Warn(std::format("the texture '{}' is not in the project", DecodeUri(uri)));
                }
                continue;
            }
            std::span<const u8> bytes;
            void* decoded = nullptr;
            if (image.buffer_view)
            {
                bytes = {cgltf_buffer_view_data(image.buffer_view), image.buffer_view->size};
            }
            else
            {
                usize size = 0;
                decoded = DecodeDataUri(uri, size);
                bytes = {static_cast<const u8*>(decoded), decoded ? size : 0};
            }
            Image pixels;
            if (bytes.empty() || !DecodeImage(bytes, pixels, error))
            {
                context.Warn(std::format("embedded image {} could not be decoded: {}", i, error));
                std::free(decoded);
                continue;
            }
            std::free(decoded);
            TextureImportSettings textureSettings;
            textureSettings.type = UsageOf(data, &image);
            TextureData texture;
            if (!BuildTexture(std::move(pixels), textureSettings, context, texture))
            {
                continue;
            }
            const std::string name =
                names.Make("texture/" + (image.name ? std::string(image.name) : std::format("Image{}", i)));
            imageGuids[i] = context.AddAsset(name, AssetType::Texture, Encode(texture));
        }

        const auto textureGuid = [&](const cgltf_texture_view& view) -> AssetGuid
        {
            if (!view.texture || !view.texture->image)
            {
                return {};
            }
            return imageGuids[static_cast<usize>(cgltf_image_index(data, view.texture->image))];
        };

        // Materials.
        std::vector<AssetGuid> materialGuids(data->materials_count);
        if (settings.importMaterials)
        {
            for (cgltf_size i = 0; i < data->materials_count; ++i)
            {
                const cgltf_material& source = data->materials[i];
                MaterialData material;
                if (source.has_pbr_metallic_roughness)
                {
                    const cgltf_pbr_metallic_roughness& pbr = source.pbr_metallic_roughness;
                    material.baseColor = {pbr.base_color_factor[0], pbr.base_color_factor[1],
                                          pbr.base_color_factor[2], pbr.base_color_factor[3]};
                    material.metallic = pbr.metallic_factor;
                    material.roughness = pbr.roughness_factor;
                    material.baseColorTexture = textureGuid(pbr.base_color_texture);
                    material.metallicRoughnessTexture = textureGuid(pbr.metallic_roughness_texture);
                }
                material.emissive = {source.emissive_factor[0], source.emissive_factor[1],
                                     source.emissive_factor[2]};
                material.normalTexture = textureGuid(source.normal_texture);
                material.occlusionTexture = textureGuid(source.occlusion_texture);
                material.emissiveTexture = textureGuid(source.emissive_texture);
                material.alphaMode = source.alpha_mode == cgltf_alpha_mode_mask    ? AlphaMode::Mask
                                     : source.alpha_mode == cgltf_alpha_mode_blend ? AlphaMode::Blend
                                                                                   : AlphaMode::Opaque;
                material.alphaCutoff = source.alpha_cutoff;
                material.doubleSided = source.double_sided != 0;
                const std::string name = names.Make(
                    "material/" + (source.name ? std::string(source.name) : std::format("Material{}", i)));
                materialGuids[i] = context.AddAsset(name, AssetType::Material, Encode(material));
            }
        }

        // Meshes: one asset per primitive.
        struct PrimitiveAssets
        {
            std::vector<ModelPart> parts;
        };
        std::vector<PrimitiveAssets> meshParts(data->meshes_count);
        for (cgltf_size m = 0; m < data->meshes_count; ++m)
        {
            const cgltf_mesh& mesh = data->meshes[m];
            const std::string meshName = mesh.name ? std::string(mesh.name) : std::format("Mesh{}", m);
            for (cgltf_size p = 0; p < mesh.primitives_count; ++p)
            {
                const cgltf_primitive& primitive = mesh.primitives[p];
                if (primitive.type != cgltf_primitive_type_triangles)
                {
                    context.Warn(
                        std::format("mesh '{}' primitive {}: only triangle lists are imported", meshName, p));
                    continue;
                }
                if (primitive.has_draco_mesh_compression)
                {
                    context.Warn(std::format("mesh '{}': Draco compression is not supported", meshName));
                    continue;
                }
                const cgltf_accessor* positions = nullptr;
                const cgltf_accessor* normals = nullptr;
                const cgltf_accessor* uvs = nullptr;
                for (cgltf_size a = 0; a < primitive.attributes_count; ++a)
                {
                    const cgltf_attribute& attribute = primitive.attributes[a];
                    if (attribute.type == cgltf_attribute_type_position)
                    {
                        positions = attribute.data;
                    }
                    else if (attribute.type == cgltf_attribute_type_normal)
                    {
                        normals = attribute.data;
                    }
                    else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0)
                    {
                        uvs = attribute.data;
                    }
                }
                if (!positions || positions->count == 0)
                {
                    context.Warn(std::format("mesh '{}' primitive {} has no positions", meshName, p));
                    continue;
                }

                MeshData out;
                out.vertices.resize(positions->count);
                for (cgltf_size v = 0; v < positions->count; ++v)
                {
                    MeshVertex& vertex = out.vertices[v];
                    cgltf_accessor_read_float(positions, v, &vertex.position.x, 3);
                    vertex.position = vertex.position * settings.scale;
                    if (normals && v < normals->count)
                    {
                        cgltf_accessor_read_float(normals, v, &vertex.normal.x, 3);
                    }
                    if (uvs && v < uvs->count)
                    {
                        cgltf_accessor_read_float(uvs, v, &vertex.uv.x, 2);
                    }
                }
                if (primitive.indices)
                {
                    out.indices.resize(primitive.indices->count);
                    for (cgltf_size i = 0; i < primitive.indices->count; ++i)
                    {
                        out.indices[i] = static_cast<u32>(cgltf_accessor_read_index(primitive.indices, i));
                    }
                }
                else
                {
                    out.indices.resize(out.vertices.size());
                    for (usize i = 0; i < out.indices.size(); ++i)
                    {
                        out.indices[i] = static_cast<u32>(i);
                    }
                }
                out.indices.resize(out.indices.size() / 3 * 3);
                if (!normals)
                {
                    if (settings.generateNormals)
                    {
                        GenerateNormals(out);
                    }
                    else
                    {
                        for (MeshVertex& vertex : out.vertices)
                        {
                            vertex.normal = {0.0f, 1.0f, 0.0f};
                        }
                    }
                }
                out.ComputeBounds();

                const std::string name = names.Make(
                    mesh.primitives_count > 1 ? std::format("mesh/{}/{}", meshName, p) : "mesh/" + meshName);
                ModelPart part;
                part.mesh = context.AddAsset(name, AssetType::Mesh, Encode(out));
                if (primitive.material)
                {
                    part.material =
                        materialGuids[static_cast<usize>(cgltf_material_index(data, primitive.material))];
                }
                meshParts[m].parts.push_back(part);
            }
        }

        // Nodes, parents first.
        ModelData model;
        const auto addNode = [&](auto& self, const cgltf_node* node, i32 parent) -> void
        {
            ModelNode out;
            out.name =
                node->name ? std::string(node->name) : std::format("Node{}", cgltf_node_index(data, node));
            out.parent = parent;
            if (node->has_matrix)
            {
                Mat4 matrix;
                std::memcpy(&matrix.columns[0].x, node->matrix, sizeof(f32) * 16);
                Decompose(matrix, out.position, out.rotation, out.scale);
            }
            else
            {
                if (node->has_translation)
                {
                    out.position = {node->translation[0], node->translation[1], node->translation[2]};
                }
                if (node->has_rotation)
                {
                    out.rotation =
                        Quat{node->rotation[0], node->rotation[1], node->rotation[2], node->rotation[3]};
                }
                if (node->has_scale)
                {
                    out.scale = {node->scale[0], node->scale[1], node->scale[2]};
                }
            }
            out.position = out.position * settings.scale;
            if (node->mesh)
            {
                out.parts = meshParts[static_cast<usize>(cgltf_mesh_index(data, node->mesh))].parts;
            }
            const i32 index = static_cast<i32>(model.nodes.size());
            model.nodes.push_back(std::move(out));
            for (cgltf_size c = 0; c < node->children_count; ++c)
            {
                self(self, node->children[c], index);
            }
        };
        const cgltf_scene* scene =
            data->scene ? data->scene : (data->scenes_count > 0 ? &data->scenes[0] : nullptr);
        if (scene)
        {
            for (cgltf_size i = 0; i < scene->nodes_count; ++i)
            {
                addNode(addNode, scene->nodes[i], -1);
            }
        }
        else
        {
            for (cgltf_size i = 0; i < data->nodes_count; ++i)
            {
                if (!data->nodes[i].parent)
                {
                    addNode(addNode, &data->nodes[i], -1);
                }
            }
        }
        if (model.nodes.empty())
        {
            // No nodes: one node per mesh, so the model still shows something.
            for (cgltf_size m = 0; m < data->meshes_count; ++m)
            {
                ModelNode node;
                node.name =
                    data->meshes[m].name ? std::string(data->meshes[m].name) : std::format("Mesh{}", m);
                node.parts = meshParts[m].parts;
                model.nodes.push_back(std::move(node));
            }
        }
        context.AddAsset("", AssetType::Model, Encode(model));
        return true;
    }
};

} // namespace

std::unique_ptr<IAssetImporter> CreateGltfImporter()
{
    return std::make_unique<GltfImporter>();
}

} // namespace aether::assets::detail
