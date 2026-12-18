#include <aether/editor/SceneSnapshot.h>
#include <aether/reflection/Serialize.h>
#include <aether/scene/SceneSerializer.h>

#include <algorithm>
#include <unordered_set>

namespace aether::editor
{
namespace
{

// Resolves references while restoring: IDs in the remap go to the new objects.
class RemapResolver final : public refl::IEntityResolver
{
public:
    RemapResolver(const Scene& scene, const IdRemap* remap)
        : m_scene(scene)
        , m_remap(remap)
    {
    }

    u64 ToStableId(u32 entity) const override { return m_scene.GetId(Entity(entity)).value; }
    u32 FromStableId(u64 stableId) const override
    {
        if (m_remap)
        {
            if (const auto it = m_remap->find(stableId); it != m_remap->end())
            {
                return m_scene.FindById(it->second).value;
            }
        }
        return m_scene.FindById(EntityId{stableId}).value;
    }

private:
    const Scene& m_scene;
    const IdRemap* m_remap;
};

EntityId Remapped(EntityId id, const IdRemap* remap)
{
    if (remap && id)
    {
        if (const auto it = remap->find(id.value); it != remap->end())
        {
            return it->second;
        }
    }
    return id;
}

void CaptureOne(const Scene& scene, Entity entity, const refl::SerializeContext& context,
                std::vector<EntitySnapshot>& out)
{
    EntitySnapshot snapshot;
    snapshot.id = scene.GetId(entity);
    snapshot.name = scene.GetEntityName(entity);
    snapshot.parent = scene.GetId(scene.GetParent(entity));
    snapshot.siblingIndex = scene.GetSiblingIndex(entity);

    // Transform first, then the rest by name: the same order scene files use.
    std::vector<const IComponentPool*> pools;
    scene.ForEachPool(
        [&](const IComponentPool& pool)
        {
            if (pool.Has(entity))
            {
                pools.push_back(&pool);
            }
        });
    std::sort(pools.begin(), pools.end(),
              [](const IComponentPool* a, const IComponentPool* b)
              {
                  const bool aTransform = a->GetType().name == Transform::kTypeName;
                  const bool bTransform = b->GetType().name == Transform::kTypeName;
                  if (aTransform != bTransform)
                  {
                      return aTransform;
                  }
                  return a->GetType().name < b->GetType().name;
              });
    for (const IComponentPool* pool : pools)
    {
        snapshot.components.Set(pool->GetType().name,
                                refl::SerializeObject(pool->GetType(), pool->GetRaw(entity), context));
    }
    if (const refl::DataNode* unknown = scene.GetUnknownComponents(entity))
    {
        snapshot.unknownComponents = *unknown;
    }
    out.push_back(std::move(snapshot));

    scene.ForEachChild(entity, [&](Entity child) { CaptureOne(scene, child, context, out); });
}

bool ValueReferences(const refl::ValueType& type, const void* value, const std::unordered_set<u32>& targets,
                     const refl::TypeRegistry& registry);

bool ObjectReferences(const refl::TypeInfo& type, const void* object, const std::unordered_set<u32>& targets,
                      const refl::TypeRegistry& registry)
{
    for (const refl::FieldInfo& field : type.fields)
    {
        const void* value = field.Get(object);
        if (field.type.kind == refl::FieldKind::List)
        {
            const usize count = field.list.size(value);
            for (usize i = 0; i < count; ++i)
            {
                if (ValueReferences(field.element, field.list.atConst(value, i), targets, registry))
                {
                    return true;
                }
            }
        }
        else if (ValueReferences(field.type, value, targets, registry))
        {
            return true;
        }
    }
    return false;
}

bool ValueReferences(const refl::ValueType& type, const void* value, const std::unordered_set<u32>& targets,
                     const refl::TypeRegistry& registry)
{
    if (type.kind == refl::FieldKind::Entity)
    {
        return targets.contains(static_cast<const Entity*>(value)->value);
    }
    if (type.kind == refl::FieldKind::Struct)
    {
        const refl::TypeInfo* nested = registry.Find(type.structType);
        return nested && ObjectReferences(*nested, value, targets, registry);
    }
    return false;
}

} // namespace

std::vector<ComponentSnapshot> CaptureReferencesTo(const Scene& scene,
                                                   std::span<const EntitySnapshot> snapshots)
{
    std::unordered_set<u32> targets;
    std::unordered_set<u64> ids;
    for (const EntitySnapshot& snapshot : snapshots)
    {
        if (const Entity entity = scene.FindById(snapshot.id))
        {
            targets.insert(entity.value);
            ids.insert(snapshot.id.value);
        }
    }
    std::vector<ComponentSnapshot> result;
    if (targets.empty())
    {
        return result;
    }
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;
    const refl::TypeRegistry& registry = context.Registry();
    scene.ForEachPool(
        [&](const IComponentPool& pool)
        {
            const std::span<const Entity> owners = pool.Entities();
            for (const Entity owner : owners)
            {
                if (ids.contains(scene.GetId(owner).value))
                {
                    continue; // restored with the snapshots themselves
                }
                const void* component = pool.GetRaw(owner);
                if (ObjectReferences(pool.GetType(), component, targets, registry))
                {
                    result.push_back({scene.GetId(owner), pool.GetType().id,
                                      refl::SerializeObject(pool.GetType(), component, context)});
                }
            }
        });
    return result;
}

std::vector<EntitySnapshot> CaptureSubtrees(const Scene& scene, std::span<const Entity> roots)
{
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;

    std::vector<EntitySnapshot> result;
    for (const Entity root : GetTopmost(scene, roots))
    {
        CaptureOne(scene, root, context, result);
    }
    return result;
}

std::vector<Entity> RestoreSnapshots(Scene& scene, std::span<const EntitySnapshot> snapshots,
                                     const IdRemap* remap)
{
    // Pass 1: create every object, parents first (snapshots are in pre-order), at the end of its parent.
    std::vector<Entity> created(snapshots.size());
    for (usize i = 0; i < snapshots.size(); ++i)
    {
        const EntitySnapshot& snapshot = snapshots[i];
        const Entity parent = scene.FindById(Remapped(snapshot.parent, remap));
        created[i] = scene.CreateEntityWithId(Remapped(snapshot.id, remap), snapshot.name, parent);
    }

    // Pass 2: sibling positions, in increasing order so earlier moves don't shift later ones.
    std::vector<usize> order;
    order.reserve(snapshots.size());
    for (usize i = 0; i < snapshots.size(); ++i)
    {
        if (created[i])
        {
            order.push_back(i);
        }
    }
    std::stable_sort(order.begin(), order.end(),
                     [&](usize a, usize b) { return snapshots[a].siblingIndex < snapshots[b].siblingIndex; });
    for (const usize i : order)
    {
        scene.SetSiblingIndex(created[i], snapshots[i].siblingIndex);
    }

    // Pass 3: components, once every object exists so references between them resolve.
    const RemapResolver resolver(scene, remap);
    refl::SerializeContext context;
    context.entities = &resolver;
    const ComponentRegistry& registry = ComponentRegistry::Global();
    for (usize i = 0; i < snapshots.size(); ++i)
    {
        if (!created[i])
        {
            continue;
        }
        const refl::DataNode& components = snapshots[i].components;
        for (usize c = 0; c < components.Size(); ++c)
        {
            const ComponentType* type = registry.FindByName(components.KeyAt(c));
            if (!type)
            {
                continue;
            }
            void* component = scene.AddComponent(created[i], type->info->id);
            refl::DeserializeObject(*type->info, component, components.At(c), context);
        }
        if (!snapshots[i].unknownComponents.IsNull())
        {
            scene.SetUnknownComponents(created[i], snapshots[i].unknownComponents);
        }
    }
    return created;
}

void DestroySnapshotRoots(Scene& scene, std::span<const EntitySnapshot> snapshots)
{
    std::unordered_set<u64> ids;
    for (const EntitySnapshot& snapshot : snapshots)
    {
        ids.insert(snapshot.id.value);
    }
    for (const EntitySnapshot& snapshot : snapshots)
    {
        if (!ids.contains(snapshot.parent.value))
        {
            scene.DestroyEntity(scene.FindById(snapshot.id));
        }
    }
}

refl::DataNode CaptureComponent(const Scene& scene, Entity entity, refl::TypeId type)
{
    const IComponentPool* pool = scene.FindPool(type);
    const void* component = pool ? pool->GetRaw(entity) : nullptr;
    if (!component)
    {
        return {};
    }
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;
    return refl::SerializeObject(pool->GetType(), component, context);
}

void RestoreComponent(Scene& scene, Entity entity, refl::TypeId type, const refl::DataNode& data)
{
    if (!scene.IsAlive(entity))
    {
        return;
    }
    void* component = scene.AddComponent(entity, type);
    if (!component)
    {
        return;
    }
    const refl::TypeInfo& info = scene.FindPool(type)->GetType();
    info.destruct(component);
    info.construct(component);
    const SceneEntityResolver resolver(scene);
    refl::SerializeContext context;
    context.entities = &resolver;
    refl::DeserializeObject(info, component, data, context);
}

std::vector<Entity> GetTopmost(const Scene& scene, std::span<const Entity> selection)
{
    std::vector<Entity> result;
    for (const Entity entity : selection)
    {
        if (!scene.IsAlive(entity) || std::find(result.begin(), result.end(), entity) != result.end())
        {
            continue;
        }
        const bool insideAnother =
            std::any_of(selection.begin(), selection.end(),
                        [&](Entity other) { return other != entity && scene.IsDescendantOf(entity, other); });
        if (!insideAnother)
        {
            result.push_back(entity);
        }
    }
    return result;
}

} // namespace aether::editor
