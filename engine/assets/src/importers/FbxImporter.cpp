#include "Importers.h"
#include <ufbx.h>

#include <array>
#include <format>
#include <unordered_map>

// FBX through ufbx. The scene is converted to the engine's space on load (right-handed, +Y up, metres), so
// node transforms and vertices come out ready to use. Like glTF, each mesh part (one per material) becomes a
// Mesh asset, each material a Material asset and each embedded texture a Texture asset.
namespace aether::assets::detail
{
namespace
{

constexpr std::array<std::string_view, 1> kFbxExtensions = {"fbx"};

struct Scene
{
    ufbx_scene* scene = nullptr;
    ~Scene()
    {
        if (scene)
        {
            ufbx_free_scene(scene);
        }
    }
};

std::string ToString(ufbx_string text)
{
    return std::string(text.data, text.length);
}

ufbx_load_opts LoadOptions()
{
    ufbx_load_opts options{};
    options.target_axes = ufbx_axes_right_handed_y_up;
    options.target_unit_meters = 1.0f;
    options.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
    options.geometry_transform_handling = UFBX_GEOMETRY_TRANSFORM_HANDLING_MODIFY_GEOMETRY;
    options.generate_missing_normals = true;
    return options;
}

// The path a texture refers to, relative to the FBX file's folder.
std::string TexturePath(const ufbx_texture& texture)
{
    std::string path = ToString(texture.relative_filename);
    if (path.empty())
    {
        path = ToString(texture.filename);
        const usize slash = path.find_last_of("/\\");
        if (slash != std::string::npos)
        {
            path = path.substr(slash + 1); // an absolute path from another machine: try the file name
        }
    }
    return DecodeUri(path);
}

Vec3 ToVec3(ufbx_vec3 v)
{
    return {static_cast<f32>(v.x), static_cast<f32>(v.y), static_cast<f32>(v.z)};
}

class FbxImporter final : public IAssetImporter
{
public:
    std::string_view GetName() const override { return "Fbx"; }
    u32 GetVersion() const override { return 1; }
    std::span<const std::string_view> GetExtensions() const override { return kFbxExtensions; }
    AssetType GetMainType() const override { return AssetType::Model; }
    const refl::TypeInfo* GetSettingsType() const override
    {
        return refl::TypeRegistry::Global().Get<ModelImportSettings>();
    }

    ImportDependencies GetDependencies(std::span<const u8> source,
                                       const fs::Path& /*sourcePath*/) const override
    {
        ImportDependencies dependencies;
        ufbx_load_opts options = LoadOptions();
        options.ignore_geometry = true;
        options.ignore_animation = true;
        options.ignore_embedded = true;
        Scene loaded;
        loaded.scene = ufbx_load_memory(source.data(), source.size(), &options, nullptr);
        if (!loaded.scene)
        {
            return dependencies;
        }
        for (const ufbx_texture* texture : loaded.scene->textures)
        {
            if (texture->type == UFBX_TEXTURE_FILE && texture->content.size == 0)
            {
                const std::string path = TexturePath(*texture);
                if (!path.empty())
                {
                    dependencies.assets.push_back(path);
                }
            }
        }
        return dependencies;
    }

    bool Import(ImportContext& context) const override
    {
        const auto& settings = context.GetSettings<ModelImportSettings>();
        const ufbx_load_opts options = LoadOptions();
        ufbx_error error{};
        Scene loaded;
        loaded.scene =
            ufbx_load_memory(context.GetSource().data(), context.GetSource().size(), &options, &error);
        if (!loaded.scene)
        {
            context.Fail(std::format("not a readable FBX file: {}",
                                     std::string_view(error.description.data, error.description.length)));
            return false;
        }
        const ufbx_scene& scene = *loaded.scene;
        UniqueNames names;

        // Textures.
        std::unordered_map<const ufbx_texture*, AssetGuid> textureGuids;
        const auto textureGuid = [&](const ufbx_material_map& map, TextureType type) -> AssetGuid
        {
            const ufbx_texture* texture = map.texture;
            if (!texture || !map.texture_enabled || texture->type != UFBX_TEXTURE_FILE)
            {
                return {};
            }
            if (const auto it = textureGuids.find(texture); it != textureGuids.end())
            {
                return it->second;
            }
            AssetGuid guid;
            if (texture->content.size > 0)
            {
                Image pixels;
                std::string decodeError;
                if (DecodeImage({static_cast<const u8*>(texture->content.data), texture->content.size},
                                pixels, decodeError))
                {
                    TextureImportSettings textureSettings;
                    textureSettings.type = type;
                    TextureData data;
                    if (BuildTexture(std::move(pixels), textureSettings, context, data))
                    {
                        const std::string name = names.Make("texture/" + ToString(texture->name));
                        guid = context.AddAsset(name, AssetType::Texture, Encode(data));
                    }
                }
                else
                {
                    context.Warn(
                        std::format("embedded texture '{}': {}", ToString(texture->name), decodeError));
                }
            }
            else
            {
                const std::string path = TexturePath(*texture);
                guid = context.ResolvePath(path);
                if (!guid)
                {
                    context.Warn(std::format("the texture '{}' is not in the project", path));
                }
            }
            textureGuids[texture] = guid;
            return guid;
        };

        // Materials.
        std::unordered_map<const ufbx_material*, AssetGuid> materialGuids;
        if (settings.importMaterials)
        {
            for (const ufbx_material* source : scene.materials)
            {
                MaterialData material;
                const ufbx_material_pbr_maps& pbr = source->pbr;
                const f32 factor =
                    pbr.base_factor.has_value ? static_cast<f32>(pbr.base_factor.value_real) : 1.0f;
                material.baseColor = {static_cast<f32>(pbr.base_color.value_vec4.x) * factor,
                                      static_cast<f32>(pbr.base_color.value_vec4.y) * factor,
                                      static_cast<f32>(pbr.base_color.value_vec4.z) * factor,
                                      pbr.base_color.value_components >= 4
                                          ? static_cast<f32>(pbr.base_color.value_vec4.w)
                                          : 1.0f};
                material.metallic = static_cast<f32>(pbr.metalness.value_real);
                material.roughness = static_cast<f32>(pbr.roughness.value_real);
                material.emissive =
                    ToVec3(pbr.emission_color.value_vec3) *
                    (pbr.emission_factor.has_value ? static_cast<f32>(pbr.emission_factor.value_real) : 1.0f);
                material.baseColorTexture = textureGuid(pbr.base_color, TextureType::Color);
                material.normalTexture = textureGuid(pbr.normal_map, TextureType::NormalMap);
                material.emissiveTexture = textureGuid(pbr.emission_color, TextureType::Color);
                const std::string name = names.Make("material/" + ToString(source->name));
                materialGuids[source] = context.AddAsset(name, AssetType::Material, Encode(material));
            }
        }

        // Meshes: one asset per material part.
        struct Part
        {
            u32 materialIndex = 0;
            ModelPart part;
        };
        std::unordered_map<const ufbx_mesh*, std::vector<Part>> meshParts;
        std::vector<u32> triangle;
        for (const ufbx_mesh* mesh : scene.meshes)
        {
            triangle.resize(mesh->max_face_triangles * 3);
            const std::string meshName =
                mesh->name.length > 0 ? ToString(mesh->name) : std::format("Mesh{}", mesh->typed_id);
            const bool hasUv = mesh->vertex_uv.exists;
            const bool hasNormal = mesh->vertex_normal.exists;
            std::vector<Part>& parts = meshParts[mesh];
            for (const ufbx_mesh_part& part : mesh->material_parts)
            {
                if (part.num_triangles == 0)
                {
                    continue;
                }
                std::vector<MeshVertex> corners;
                corners.reserve(part.num_triangles * 3);
                for (const u32 faceIndex : part.face_indices)
                {
                    const ufbx_face face = mesh->faces[faceIndex];
                    const u32 count = ufbx_triangulate_face(triangle.data(), triangle.size(), mesh, face);
                    for (u32 i = 0; i < count * 3; ++i)
                    {
                        const u32 index = triangle[i];
                        MeshVertex vertex;
                        vertex.position =
                            ToVec3(ufbx_get_vertex_vec3(&mesh->vertex_position, index)) * settings.scale;
                        if (hasNormal)
                        {
                            vertex.normal = ToVec3(ufbx_get_vertex_vec3(&mesh->vertex_normal, index));
                        }
                        if (hasUv)
                        {
                            const ufbx_vec2 uv = ufbx_get_vertex_vec2(&mesh->vertex_uv, index);
                            // FBX puts the UV origin at the bottom-left, D3D at the top-left.
                            vertex.uv = {static_cast<f32>(uv.x), 1.0f - static_cast<f32>(uv.y)};
                        }
                        corners.push_back(vertex);
                    }
                }
                MeshData out;
                WeldVertices(corners, out);
                if (!hasNormal && settings.generateNormals)
                {
                    GenerateNormals(out);
                }
                out.ComputeBounds();
                const std::string name = names.Make(mesh->material_parts.count > 1
                                                        ? std::format("mesh/{}/{}", meshName, part.index)
                                                        : "mesh/" + meshName);
                ModelPart modelPart;
                modelPart.mesh = context.AddAsset(name, AssetType::Mesh, Encode(out));
                if (part.index < mesh->materials.count)
                {
                    const auto it = materialGuids.find(mesh->materials.data[part.index]);
                    if (it != materialGuids.end())
                    {
                        modelPart.material = it->second;
                    }
                }
                parts.push_back({part.index, modelPart});
            }
        }

        // Nodes, parents first. The root node only holds the scene; its children are the model's roots.
        ModelData model;
        const auto addNode = [&](auto& self, const ufbx_node* node, i32 parent) -> void
        {
            ModelNode out;
            out.name = node->name.length > 0 ? ToString(node->name) : std::format("Node{}", node->typed_id);
            out.parent = parent;
            const ufbx_transform& transform = node->local_transform;
            out.position = ToVec3(transform.translation) * settings.scale;
            out.rotation =
                Quat{static_cast<f32>(transform.rotation.x), static_cast<f32>(transform.rotation.y),
                     static_cast<f32>(transform.rotation.z), static_cast<f32>(transform.rotation.w)};
            out.scale = ToVec3(transform.scale);
            if (node->mesh)
            {
                for (const Part& part : meshParts[node->mesh])
                {
                    ModelPart modelPart = part.part;
                    // A node may override the mesh's materials.
                    if (part.materialIndex < node->materials.count)
                    {
                        const auto it = materialGuids.find(node->materials.data[part.materialIndex]);
                        if (it != materialGuids.end())
                        {
                            modelPart.material = it->second;
                        }
                    }
                    out.parts.push_back(modelPart);
                }
            }
            const i32 index = static_cast<i32>(model.nodes.size());
            model.nodes.push_back(std::move(out));
            for (const ufbx_node* child : node->children)
            {
                self(self, child, index);
            }
        };
        for (const ufbx_node* child : scene.root_node->children)
        {
            addNode(addNode, child, -1);
        }
        context.AddAsset("", AssetType::Model, Encode(model));
        return true;
    }
};

} // namespace

std::unique_ptr<IAssetImporter> CreateFbxImporter()
{
    return std::make_unique<FbxImporter>();
}

} // namespace aether::assets::detail
