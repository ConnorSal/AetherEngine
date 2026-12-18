#include <aether/reflection/Serialize.h>
#include <aether/reflection/Yaml.h>
#include <aether/scene/SceneSerializer.h>

#include <algorithm>
#include <format>

namespace aether
{
namespace
{

using refl::DataNode;

constexpr std::string_view kFormatName = "AetherScene";
constexpr std::string_view kHeader = "AetherEngine scene. Plain text with stable IDs so it merges in Git.\n"
                                     "See docs/scene-format.md before editing by hand.";

class SceneEntityResolver final : public refl::IEntityResolver
{
public:
    explicit SceneEntityResolver(const Scene& scene)
        : m_scene(scene)
    {
    }

    u64 ToStableId(u32 entity) const override { return m_scene.GetId(Entity(entity)).value; }
    u32 FromStableId(u64 stableId) const override { return m_scene.FindById(EntityId{stableId}).value; }

private:
    const Scene& m_scene;
};

DataNode SerializeEntity(const Scene& scene, Entity entity, const std::vector<const IComponentPool*>& pools,
                         const refl::SerializeContext& context)
{
    DataNode object = DataNode::MakeMap();
    object.Set("id", DataNode::MakeScalar(scene.GetId(entity).ToString()));
    object.Set("name", DataNode::MakeString(scene.GetEntityName(entity)));
    if (const Entity parent = scene.GetParent(entity))
    {
        object.Set("parent", DataNode::MakeScalar(scene.GetId(parent).ToString()));
    }
    object.Set("order", DataNode::MakeScalar(std::to_string(scene.GetSiblingIndex(entity))));

    // Transform first, then the other components by type name. Unknown components (kept from loading) slot
    // into the same name order.
    struct Entry
    {
        std::string_view name;
        DataNode data;
    };
    std::vector<Entry> entries;
    for (const IComponentPool* pool : pools)
    {
        if (const void* component = pool->GetRaw(entity))
        {
            entries.push_back(
                {pool->GetType().name, refl::SerializeObject(pool->GetType(), component, context)});
        }
    }
    if (const DataNode* unknown = scene.GetUnknownComponents(entity))
    {
        for (usize i = 0; i < unknown->Size(); ++i)
        {
            entries.push_back({unknown->KeyAt(i), unknown->At(i)});
        }
    }
    std::stable_sort(entries.begin(), entries.end(),
                     [](const Entry& a, const Entry& b)
                     {
                         const bool aTransform = a.name == Transform::kTypeName;
                         const bool bTransform = b.name == Transform::kTypeName;
                         if (aTransform != bTransform)
                         {
                             return aTransform;
                         }
                         return a.name < b.name;
                     });

    DataNode components = DataNode::MakeMap();
    for (Entry& entry : entries)
    {
        components.Set(entry.name, std::move(entry.data));
    }
    object.Set("components", std::move(components));
    return object;
}

std::optional<u64> ReadId(const DataNode* node)
{
    if (!node || !node->IsScalar())
    {
        return std::nullopt;
    }
    return refl::ParseStableId(node->Text());
}

std::string LineOf(const DataNode& node)
{
    return node.Line() > 0 ? std::format("line {}: ", node.Line()) : std::string();
}

} // namespace

std::string SaveSceneToText(const Scene& scene)
{
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;

    DataNode root = DataNode::MakeMap();
    root.Set("format", DataNode::MakeScalar(kFormatName));
    root.Set("version", DataNode::MakeScalar(std::to_string(kSceneFormatVersion)));
    root.Set("name", DataNode::MakeString(scene.GetName()));
    root.Set("settings", refl::Serialize(scene.GetSettings(), context));

    std::vector<const IComponentPool*> pools;
    scene.ForEachPool([&](const IComponentPool& pool) { pools.push_back(&pool); });

    std::vector<Entity> entities;
    entities.reserve(scene.GetEntityCount());
    scene.ForEachEntity([&](Entity entity) { entities.push_back(entity); });
    std::sort(entities.begin(), entities.end(),
              [&](Entity a, Entity b) { return scene.GetId(a) < scene.GetId(b); });

    DataNode objects = DataNode::MakeSequence();
    for (const Entity entity : entities)
    {
        objects.Append(SerializeEntity(scene, entity, pools, context));
    }
    root.Set("objects", std::move(objects));
    return refl::WriteYaml(root, kHeader);
}

SceneLoadResult LoadSceneFromText(Scene& scene, std::string_view text)
{
    SceneLoadResult result;
    refl::YamlError yamlError;
    const std::optional<DataNode> parsed = refl::ParseYaml(text, &yamlError);
    if (!parsed)
    {
        result.error = yamlError.message;
        result.errorLine = yamlError.line;
        return result;
    }
    const DataNode& root = *parsed;

    const DataNode* format = root.Find("format");
    if (!format || format->Text() != kFormatName)
    {
        result.error = std::format("not a scene file (expected 'format: {}' at the top)", kFormatName);
        result.errorLine = format ? format->Line() : 1;
        return result;
    }
    const DataNode* versionNode = root.Find("version");
    const std::optional<i64> version = versionNode ? versionNode->AsInt() : std::nullopt;
    if (!version || *version < 1)
    {
        result.error = "missing or invalid 'version'";
        result.errorLine = versionNode ? versionNode->Line() : 1;
        return result;
    }
    if (*version > kSceneFormatVersion)
    {
        result.error = std::format("the scene was saved by a newer AetherEngine (format version {}, this "
                                   "build reads up to {})",
                                   *version, kSceneFormatVersion);
        result.errorLine = versionNode->Line();
        return result;
    }
    const DataNode* objects = root.Find("objects");
    if (objects && !objects->IsSequence() && !objects->IsNull())
    {
        result.error = "'objects' must be a list";
        result.errorLine = objects->Line();
        return result;
    }

    // From here on the load always succeeds; problems become warnings.
    scene.Clear();
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;
    context.warnings = &result.warnings;

    if (const DataNode* name = root.Find("name"); name && name->IsScalar())
    {
        scene.SetName(name->Text());
    }
    if (const DataNode* settings = root.Find("settings"))
    {
        refl::Deserialize(scene.GetSettings(), *settings, context);
    }

    // Pass 1: create every object with its ID, so references in any order resolve.
    struct Loaded
    {
        Entity entity;
        u64 id = 0;
        u64 parentId = 0;
        u32 order = 0;
        const DataNode* data = nullptr;
    };
    std::vector<Loaded> loaded;
    const usize count = objects ? objects->Size() : 0;
    loaded.reserve(count);
    for (usize i = 0; i < count; ++i)
    {
        const DataNode& object = objects->At(i);
        if (!object.IsMap())
        {
            result.warnings.push_back(LineOf(object) +
                                      "an object must be a list of 'key: value' lines; skipped");
            continue;
        }
        const std::optional<u64> id = ReadId(object.Find("id"));
        if (!id || *id == 0)
        {
            result.warnings.push_back(LineOf(object) +
                                      "object without a valid 'id' (16 hex digits); skipped");
            continue;
        }
        const DataNode* nameNode = object.Find("name");
        const std::string_view name =
            nameNode ? std::string_view(nameNode->Text()) : std::string_view("GameObject");
        const Entity entity = scene.CreateEntityWithId(EntityId{*id}, name);
        if (!entity)
        {
            result.warnings.push_back(LineOf(object) + std::format("a second object has the ID {}; skipped",
                                                                   refl::FormatStableId(*id)));
            continue;
        }
        Loaded entry;
        entry.entity = entity;
        entry.id = *id;
        entry.data = &object;
        if (const DataNode* parent = object.Find("parent"); parent && !parent->IsNull())
        {
            const std::optional<u64> parentId = ReadId(parent);
            if (parentId)
            {
                entry.parentId = *parentId;
            }
            else
            {
                result.warnings.push_back(LineOf(*parent) + "invalid 'parent' ID; the object becomes a root");
            }
        }
        if (const DataNode* order = object.Find("order"))
        {
            const std::optional<i64> value = order->AsInt();
            entry.order = value && *value >= 0 ? static_cast<u32>(*value) : 0;
        }
        loaded.push_back(entry);
    }

    // Pass 2: the hierarchy. Siblings are linked in (order, id) order, so two objects that were given the
    // same position by a merge still load the same way everywhere.
    std::vector<Loaded*> sorted;
    sorted.reserve(loaded.size());
    for (Loaded& entry : loaded)
    {
        sorted.push_back(&entry);
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const Loaded* a, const Loaded* b)
              {
                  if (a->parentId != b->parentId)
                  {
                      return a->parentId < b->parentId;
                  }
                  if (a->order != b->order)
                  {
                      return a->order < b->order;
                  }
                  return a->id < b->id;
              });
    for (const Loaded* entry : sorted)
    {
        Entity parent;
        if (entry->parentId != 0)
        {
            parent = scene.FindById(EntityId{entry->parentId});
            if (!parent)
            {
                result.warnings.push_back(LineOf(*entry->data) +
                                          std::format("parent {} not found; the object becomes a root",
                                                      refl::FormatStableId(entry->parentId)));
            }
        }
        if (!scene.SetParent(entry->entity, parent, false))
        {
            result.warnings.push_back(LineOf(*entry->data) +
                                      "the parent is the object itself or one of its children; the object "
                                      "becomes a root");
            scene.SetParent(entry->entity, {}, false);
        }
    }

    // Pass 3: components.
    const ComponentRegistry& registry = ComponentRegistry::Global();
    for (const Loaded& entry : loaded)
    {
        const DataNode* components = entry.data->Find("components");
        if (!components || components->IsNull())
        {
            continue;
        }
        if (!components->IsMap())
        {
            result.warnings.push_back(LineOf(*components) + "'components' must be 'Type:' entries; skipped");
            continue;
        }
        DataNode unknown = DataNode::MakeMap();
        for (usize i = 0; i < components->Size(); ++i)
        {
            const std::string& typeName = components->KeyAt(i);
            const DataNode& data = components->At(i);
            const ComponentType* type = registry.FindByName(typeName);
            if (!type)
            {
                result.warnings.push_back(LineOf(data) +
                                          std::format("unknown component '{}' kept as it is", typeName));
                unknown.Set(typeName, data);
                continue;
            }
            void* component = scene.AddComponent(entry.entity, type->info->id);
            refl::DeserializeObject(*type->info, component, data, context);
        }
        scene.SetUnknownComponents(entry.entity, std::move(unknown));
    }

    scene.UpdateWorldTransforms();
    result.success = true;
    return result;
}

} // namespace aether
