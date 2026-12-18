#include <aether/core/Log.h>
#include <aether/scene/Scene.h>

#include <vector>

namespace aether
{
namespace
{
constexpr std::string_view kLog = "Scene";
const std::string kEmptyName;
const Mat4 kIdentity;
} // namespace

Scene::Scene(std::string name)
    : m_name(std::move(name))
{
    RegisterSceneTypes();
    m_transforms = &GetPool<Transform>();
}

Scene::~Scene() = default;

Scene::EntityRecord& Scene::Record(Entity entity)
{
    EntityRecord* record = m_entities.Get(entity);
    AE_ASSERT_MSG(record != nullptr, "Use of a destroyed or invalid game object");
    return *record;
}

const Scene::EntityRecord& Scene::Record(Entity entity) const
{
    const EntityRecord* record = m_entities.Get(entity);
    AE_ASSERT_MSG(record != nullptr, "Use of a destroyed or invalid game object");
    return *record;
}

Entity Scene::CreateEntity(std::string_view name, Entity parent)
{
    EntityId id = EntityId::Generate();
    while (m_byId.contains(id.value))
    {
        id = EntityId::Generate();
    }
    return CreateEntityWithId(id, name, parent);
}

Entity Scene::CreateEntityWithId(EntityId id, std::string_view name, Entity parent)
{
    if (!id.IsValid() || m_byId.contains(id.value))
    {
        return {};
    }
    if (parent && !IsAlive(parent))
    {
        AE_LOG_WARN(kLog, "CreateEntity: the parent is not alive; creating '{}' as a root object", name);
        parent = {};
    }
    const Entity entity = m_entities.Allocate();
    EntityRecord& record = Record(entity);
    record.id = id;
    record.name = std::string(name);
    m_byId.emplace(id.value, entity);
    if (m_worldMatrices.size() < m_entities.Capacity())
    {
        m_worldMatrices.resize(m_entities.Capacity());
    }
    m_worldMatrices[entity.GetIndex()] = Mat4::Identity();
    m_transforms->Emplace(entity);
    Link(entity, parent, {});
    return entity;
}

void Scene::DestroyEntity(Entity entity)
{
    if (!IsAlive(entity))
    {
        return;
    }
    // Children first, deepest last-in-first-out, so every record is still valid while it is unlinked.
    std::vector<Entity> subtree;
    subtree.push_back(entity);
    for (usize i = 0; i < subtree.size(); ++i)
    {
        ForEachChild(subtree[i], [&](Entity child) { subtree.push_back(child); });
    }
    Detach(entity);
    for (auto it = subtree.rbegin(); it != subtree.rend(); ++it)
    {
        const Entity doomed = *it;
        for (const auto& pool : m_pools)
        {
            if (pool)
            {
                pool->Remove(doomed);
            }
        }
        m_byId.erase(Record(doomed).id.value);
        m_entities.Free(doomed);
    }
}

void Scene::Clear()
{
    std::vector<Entity> roots;
    ForEachRoot([&](Entity root) { roots.push_back(root); });
    for (const Entity root : roots)
    {
        DestroyEntity(root);
    }
    m_settings = SceneSettings{};
}

EntityId Scene::GetId(Entity entity) const
{
    const EntityRecord* record = m_entities.Get(entity);
    return record ? record->id : EntityId{};
}

Entity Scene::FindById(EntityId id) const
{
    const auto it = m_byId.find(id.value);
    return it != m_byId.end() ? it->second : Entity{};
}

Entity Scene::FindByName(std::string_view name) const
{
    Entity found;
    ForEachEntity(
        [&](Entity entity)
        {
            if (!found && Record(entity).name == name)
            {
                found = entity;
            }
        });
    return found;
}

const std::string& Scene::GetEntityName(Entity entity) const
{
    const EntityRecord* record = m_entities.Get(entity);
    return record ? record->name : kEmptyName;
}

void Scene::SetEntityName(Entity entity, std::string_view name)
{
    Record(entity).name = std::string(name);
}

bool Scene::IsDescendantOf(Entity entity, Entity ancestor) const
{
    if (!IsAlive(entity) || !IsAlive(ancestor))
    {
        return false;
    }
    for (Entity e = Record(entity).parent; e; e = Record(e).parent)
    {
        if (e == ancestor)
        {
            return true;
        }
    }
    return false;
}

void Scene::Detach(Entity entity)
{
    EntityRecord& record = Record(entity);
    const Entity parent = record.parent;
    Entity& first = parent ? Record(parent).firstChild : m_firstRoot;
    Entity& last = parent ? Record(parent).lastChild : m_lastRoot;
    u32& count = parent ? Record(parent).childCount : m_rootCount;

    if (record.previousSibling)
    {
        Record(record.previousSibling).nextSibling = record.nextSibling;
    }
    else
    {
        first = record.nextSibling;
    }
    if (record.nextSibling)
    {
        Record(record.nextSibling).previousSibling = record.previousSibling;
    }
    else
    {
        last = record.previousSibling;
    }
    --count;
    record.parent = {};
    record.previousSibling = {};
    record.nextSibling = {};
}

void Scene::Link(Entity entity, Entity parent, Entity before)
{
    EntityRecord& record = Record(entity);
    Entity& first = parent ? Record(parent).firstChild : m_firstRoot;
    Entity& last = parent ? Record(parent).lastChild : m_lastRoot;
    u32& count = parent ? Record(parent).childCount : m_rootCount;

    record.parent = parent;
    if (!before)
    {
        record.previousSibling = last;
        record.nextSibling = {};
        if (last)
        {
            Record(last).nextSibling = entity;
        }
        else
        {
            first = entity;
        }
        last = entity;
    }
    else
    {
        EntityRecord& next = Record(before);
        record.previousSibling = next.previousSibling;
        record.nextSibling = before;
        if (next.previousSibling)
        {
            Record(next.previousSibling).nextSibling = entity;
        }
        else
        {
            first = entity;
        }
        next.previousSibling = entity;
    }
    ++count;
}

bool Scene::SetParent(Entity child, Entity parent, bool keepWorldTransform)
{
    if (!IsAlive(child) || (parent && !IsAlive(parent)))
    {
        return false;
    }
    if (parent == child || (parent && IsDescendantOf(parent, child)))
    {
        return false; // would make a cycle
    }
    const Mat4 world = keepWorldTransform ? ComputeWorldMatrix(child) : Mat4{};
    Detach(child);
    Link(child, parent, {});
    if (keepWorldTransform)
    {
        const Mat4 local = parent ? Inverse(ComputeWorldMatrix(parent)) * world : world;
        Transform& transform = GetTransform(child);
        Decompose(local, transform.position, transform.rotation, transform.scale);
    }
    return true;
}

void Scene::SetSiblingIndex(Entity entity, u32 index)
{
    if (!IsAlive(entity))
    {
        return;
    }
    const Entity parent = Record(entity).parent;
    Detach(entity);
    Entity before = parent ? Record(parent).firstChild : m_firstRoot;
    for (u32 i = 0; i < index && before; ++i)
    {
        before = Record(before).nextSibling;
    }
    Link(entity, parent, before);
}

u32 Scene::GetSiblingIndex(Entity entity) const
{
    u32 index = 0;
    for (Entity e = Record(entity).previousSibling; e; e = Record(e).previousSibling)
    {
        ++index;
    }
    return index;
}

Entity Scene::GetParent(Entity entity) const
{
    return Record(entity).parent;
}

Entity Scene::GetFirstChild(Entity entity) const
{
    return Record(entity).firstChild;
}

Entity Scene::GetNextSibling(Entity entity) const
{
    return Record(entity).nextSibling;
}

u32 Scene::GetChildCount(Entity entity) const
{
    return Record(entity).childCount;
}

void Scene::UpdateWorldTransforms()
{
    if (m_worldMatrices.size() < m_entities.Capacity())
    {
        m_worldMatrices.resize(m_entities.Capacity());
    }
    // Pre-order walk: every parent is computed before its children.
    ForEachEntity(
        [&](Entity entity)
        {
            const EntityRecord& record = Record(entity);
            const Mat4 local = m_transforms->TryGet(entity)->LocalMatrix();
            m_worldMatrices[entity.GetIndex()] =
                record.parent ? m_worldMatrices[record.parent.GetIndex()] * local : local;
        });
}

const Mat4& Scene::GetWorldMatrix(Entity entity) const
{
    if (!IsAlive(entity))
    {
        return kIdentity;
    }
    return m_worldMatrices[entity.GetIndex()];
}

Mat4 Scene::ComputeWorldMatrix(Entity entity) const
{
    Mat4 world = GetTransform(entity).LocalMatrix();
    for (Entity parent = Record(entity).parent; parent; parent = Record(parent).parent)
    {
        world = GetTransform(parent).LocalMatrix() * world;
    }
    return world;
}

IComponentPool& Scene::CreatePool(const ComponentType& type)
{
    if (type.index >= m_pools.size())
    {
        m_pools.resize(static_cast<usize>(type.index) + 1);
    }
    std::unique_ptr<IComponentPool>& slot = m_pools[type.index];
    if (!slot)
    {
        slot = type.createPool(*type.info);
        m_poolsById[type.info->id] = slot.get();
    }
    return *slot;
}

void* Scene::AddComponent(Entity entity, refl::TypeId typeId)
{
    if (!IsAlive(entity))
    {
        return nullptr;
    }
    const ComponentType* type = ComponentRegistry::Global().Find(typeId);
    if (!type)
    {
        return nullptr;
    }
    return CreatePool(*type).AddDefault(entity);
}

bool Scene::RemoveComponent(Entity entity, refl::TypeId typeId)
{
    if (typeId == refl::TypeIdOf<Transform>())
    {
        return false; // every game object keeps its Transform
    }
    IComponentPool* pool = FindPool(typeId);
    return pool && pool->Remove(entity);
}

IComponentPool* Scene::FindPool(refl::TypeId typeId) const
{
    const auto it = m_poolsById.find(typeId);
    return it != m_poolsById.end() ? it->second : nullptr;
}

const refl::DataNode* Scene::GetUnknownComponents(Entity entity) const
{
    const EntityRecord* record = m_entities.Get(entity);
    return record ? record->unknownComponents.get() : nullptr;
}

void Scene::SetUnknownComponents(Entity entity, refl::DataNode components)
{
    EntityRecord& record = Record(entity);
    if (components.IsNull() || components.Empty())
    {
        record.unknownComponents.reset();
    }
    else
    {
        record.unknownComponents = std::make_unique<refl::DataNode>(std::move(components));
    }
}

} // namespace aether
