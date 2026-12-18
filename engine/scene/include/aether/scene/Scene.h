#pragma once

#include <aether/core/Handle.h>
#include <aether/math/Mat4.h>
#include <aether/reflection/DataNode.h>
#include <aether/scene/ComponentPool.h>
#include <aether/scene/ComponentRegistry.h>
#include <aether/scene/Components.h>
#include <aether/scene/Entity.h>

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aether
{

// A scene: game objects in a transform hierarchy, with components stored per type in packed arrays.
//
// Every game object has a name, a stable EntityId (saved in scene files) and a Transform. Other components
// are added with Add<T>(). Children are kept in order (the order the Hierarchy panel shows and the file
// saves); so are the root objects.
//
//   Scene scene("Level 1");
//   Entity ship = scene.CreateEntity("Ship");
//   scene.GetTransform(ship).position = {0, 1, 0};
//   scene.Add<MeshRenderer>(ship).mesh = AssetRef(builtin::kCube);
//   Entity turret = scene.CreateEntity("Turret", ship);
//   scene.Each<MeshRenderer>([&](Entity e, MeshRenderer& mesh) { ... });
//
// A scene is used from one thread at a time.
class Scene
{
public:
    explicit Scene(std::string name = "Untitled");
    ~Scene();
    AE_NON_COPYABLE(Scene);

    const std::string& GetName() const { return m_name; }
    void SetName(std::string_view name) { m_name = std::string(name); }
    SceneSettings& GetSettings() { return m_settings; }
    const SceneSettings& GetSettings() const { return m_settings; }

    // Game objects ----------------------------------------------------------------------------------------

    // Creates a game object with a new stable ID and a default Transform, as the last child of `parent` (or
    // the last root object).
    Entity CreateEntity(std::string_view name = "GameObject", Entity parent = {});
    // Same with a given ID (loading, prefabs, undo). Returns a null Entity if the ID is invalid or taken.
    Entity CreateEntityWithId(EntityId id, std::string_view name, Entity parent = {});
    // Destroys the game object, its components and all its children.
    void DestroyEntity(Entity entity);
    // Removes every game object.
    void Clear();

    bool IsAlive(Entity entity) const { return m_entities.IsAlive(entity); }
    u32 GetEntityCount() const { return m_entities.Count(); }

    EntityId GetId(Entity entity) const;
    Entity FindById(EntityId id) const;
    // The first object with this name, in hierarchy order. Null if none.
    Entity FindByName(std::string_view name) const;

    const std::string& GetEntityName(Entity entity) const;
    void SetEntityName(Entity entity, std::string_view name);

    // Calls fn(Entity) for every game object, in hierarchy order (each parent before its children).
    template<typename Fn>
    void ForEachEntity(Fn&& fn) const;

    // Hierarchy -------------------------------------------------------------------------------------------

    // Moves `child` to the end of `parent`'s children, or to the end of the root objects when `parent` is
    // null. With keepWorldTransform the object stays where it is in the world (its local Transform changes);
    // without it, the local Transform is kept. Returns false (and changes nothing) if `parent` is `child`
    // or one of its descendants.
    bool SetParent(Entity child, Entity parent, bool keepWorldTransform = true);
    // Moves the object to position `index` among its siblings (clamped to the last position).
    void SetSiblingIndex(Entity entity, u32 index);
    u32 GetSiblingIndex(Entity entity) const;

    Entity GetParent(Entity entity) const;
    Entity GetFirstChild(Entity entity) const;
    Entity GetNextSibling(Entity entity) const;
    u32 GetChildCount(Entity entity) const;
    Entity GetFirstRoot() const { return m_firstRoot; }
    u32 GetRootCount() const { return m_rootCount; }
    bool IsDescendantOf(Entity entity, Entity ancestor) const;

    // Calls fn(Entity) for each direct child, in order.
    template<typename Fn>
    void ForEachChild(Entity parent, Fn&& fn) const;
    template<typename Fn>
    void ForEachRoot(Fn&& fn) const
    {
        ForEachChild(Entity{}, std::forward<Fn>(fn));
    }

    // Transforms --------------------------------------------------------------------------------------------

    Transform& GetTransform(Entity entity) { return Get<Transform>(entity); }
    const Transform& GetTransform(Entity entity) const { return Get<Transform>(entity); }

    // Computes every object's world matrix (parent world * local) in one pass over the hierarchy. Call once
    // a frame after gameplay changed transforms and before rendering. Allocates nothing once the scene has
    // stopped growing.
    void UpdateWorldTransforms();
    // The world matrix from the last UpdateWorldTransforms().
    const Mat4& GetWorldMatrix(Entity entity) const;
    // Computes the world matrix now by walking up the parents (for objects changed since the last update).
    Mat4 ComputeWorldMatrix(Entity entity) const;

    // Components --------------------------------------------------------------------------------------------

    template<typename T, typename... Args>
    T& Add(Entity entity, Args&&... args)
    {
        AE_ASSERT_MSG(IsAlive(entity), "Add<{}> on a destroyed game object", T::kTypeName);
        return GetPool<T>().Emplace(entity, std::forward<Args>(args)...);
    }

    template<typename T>
    T* TryGet(Entity entity)
    {
        ComponentPool<T>* pool = FindPool<T>();
        return pool ? pool->TryGet(entity) : nullptr;
    }
    template<typename T>
    const T* TryGet(Entity entity) const
    {
        return const_cast<Scene*>(this)->TryGet<T>(entity);
    }

    template<typename T>
    T& Get(Entity entity)
    {
        T* component = TryGet<T>(entity);
        AE_ASSERT_MSG(component != nullptr, "The game object has no {}", T::kTypeName);
        return *component;
    }
    template<typename T>
    const T& Get(Entity entity) const
    {
        return const_cast<Scene*>(this)->Get<T>(entity);
    }

    template<typename T>
    bool Has(Entity entity) const
    {
        return TryGet<T>(entity) != nullptr;
    }

    // Every game object keeps its Transform: removing it is refused.
    template<typename T>
    bool Remove(Entity entity)
    {
        static_assert(!std::is_same_v<T, Transform>, "Every game object keeps its Transform");
        ComponentPool<T>* pool = FindPool<T>();
        return pool && pool->Remove(entity);
    }

    // The pool of T, created on first use. T must be a registered component (ComponentRegistry).
    template<typename T>
    ComponentPool<T>& GetPool()
    {
        const u32 index = ComponentIndexOf<T>();
        if (index < m_pools.size() && m_pools[index])
        {
            return static_cast<ComponentPool<T>&>(*m_pools[index]);
        }
        const ComponentType* type = ComponentRegistry::Global().Find(refl::TypeIdOf<T>());
        AE_ASSERT_MSG(type != nullptr, "'{}' is not a registered component type", T::kTypeName);
        return static_cast<ComponentPool<T>&>(CreatePool(*type));
    }

    template<typename T>
    ComponentPool<T>* FindPool()
    {
        const u32 index = ComponentIndexOf<T>();
        return index < m_pools.size() ? static_cast<ComponentPool<T>*>(m_pools[index].get()) : nullptr;
    }

    // Calls fn(Entity, T&) for every component of type T, in pool order.
    template<typename T, typename Fn>
    void Each(Fn&& fn)
    {
        if (ComponentPool<T>* pool = FindPool<T>())
        {
            const std::span<const Entity> entities = pool->Entities();
            const std::span<T> components = pool->Components();
            for (usize i = 0; i < components.size(); ++i)
            {
                fn(entities[i], components[i]);
            }
        }
    }

    // Calls fn(Entity, const T&) for every component of type T, in pool order.
    template<typename T, typename Fn>
    void Each(Fn&& fn) const
    {
        const_cast<Scene*>(this)->Each<T>([&](Entity entity, const T& component) { fn(entity, component); });
    }

    // Type-erased access by type ID (serializer, Inspector, scripting).
    void* AddComponent(Entity entity, refl::TypeId type);
    bool RemoveComponent(Entity entity, refl::TypeId type);
    IComponentPool* FindPool(refl::TypeId type) const;
    // Calls fn(IComponentPool&) for every pool that exists.
    template<typename Fn>
    void ForEachPool(Fn&& fn) const
    {
        for (const auto& pool : m_pools)
        {
            if (pool)
            {
                fn(*pool);
            }
        }
    }

    // Components of types this program does not know (for example from a script assembly that is not loaded),
    // read from a file and kept as they were so that saving does not lose them. A map of type name to data.
    const refl::DataNode* GetUnknownComponents(Entity entity) const;
    void SetUnknownComponents(Entity entity, refl::DataNode components);

private:
    struct EntityRecord
    {
        EntityId id;
        std::string name;
        Entity parent;
        Entity firstChild;
        Entity lastChild;
        Entity previousSibling;
        Entity nextSibling;
        u32 childCount = 0;
        std::unique_ptr<refl::DataNode> unknownComponents;
    };

    EntityRecord& Record(Entity entity);
    const EntityRecord& Record(Entity entity) const;
    IComponentPool& CreatePool(const ComponentType& type);
    void Detach(Entity entity);
    // Links `entity` (detached) into `parent`'s children (null: the roots) before `before` (null: at the
    // end).
    void Link(Entity entity, Entity parent, Entity before);

    std::string m_name;
    SceneSettings m_settings;
    HandlePool<EntityRecord, EntityTag> m_entities;
    std::unordered_map<u64, Entity> m_byId;
    std::vector<std::unique_ptr<IComponentPool>> m_pools; // by ComponentType::index
    std::unordered_map<refl::TypeId, IComponentPool*> m_poolsById;
    ComponentPool<Transform>* m_transforms = nullptr;
    std::vector<Mat4> m_worldMatrices; // by entity slot
    Entity m_firstRoot;
    Entity m_lastRoot;
    u32 m_rootCount = 0;
};

template<typename Fn>
void Scene::ForEachChild(Entity parent, Fn&& fn) const
{
    Entity child = parent ? Record(parent).firstChild : m_firstRoot;
    while (child)
    {
        const Entity next = Record(child).nextSibling; // fn may not destroy `child`, but read ahead anyway
        fn(child);
        child = next;
    }
}

template<typename Fn>
void Scene::ForEachEntity(Fn&& fn) const
{
    Entity entity = m_firstRoot;
    while (entity)
    {
        fn(entity);
        const EntityRecord& record = Record(entity);
        if (record.firstChild)
        {
            entity = record.firstChild;
            continue;
        }
        while (entity && !Record(entity).nextSibling)
        {
            entity = Record(entity).parent;
        }
        if (entity)
        {
            entity = Record(entity).nextSibling;
        }
    }
}

} // namespace aether
