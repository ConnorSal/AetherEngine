#pragma once

#include <aether/reflection/TypeInfo.h>
#include <aether/scene/Entity.h>

#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace aether
{

// Storage for one component type: a sparse set. Components sit in one packed array with no holes (the
// "dense" array), in the same order as the entity array beside it, so systems iterate them linearly. A
// sparse array indexed by the entity's slot finds an entity's component in O(1). Removing swaps the last
// component into the hole, so the order of a pool changes when components are removed.
//
// Do not add or remove components of a type while iterating its pool.
class IComponentPool
{
public:
    explicit IComponentPool(const refl::TypeInfo& type)
        : m_type(&type)
    {
    }
    virtual ~IComponentPool() = default;
    AE_NON_COPYABLE(IComponentPool);

    const refl::TypeInfo& GetType() const { return *m_type; }

    bool Has(Entity entity) const
    {
        const u32 index = entity.GetIndex();
        return entity.IsValid() && index < m_sparse.size() && m_sparse[index] != kNone &&
               m_entities[m_sparse[index]] == entity;
    }

    u32 Size() const { return static_cast<u32>(m_entities.size()); }
    bool Empty() const { return m_entities.empty(); }
    // The entity that owns each component, in pool order.
    std::span<const Entity> Entities() const { return m_entities; }

    // Type-erased access, used by the serializer and (later) the Inspector and scripting.
    virtual void* AddDefault(Entity entity) = 0; // returns the existing component if there is one
    virtual bool Remove(Entity entity) = 0;
    virtual void* GetRaw(Entity entity) = 0;
    virtual void Clear() = 0;
    const void* GetRaw(Entity entity) const { return const_cast<IComponentPool*>(this)->GetRaw(entity); }

protected:
    static constexpr u32 kNone = ~0u;

    // Index of the entity's component in the dense arrays, or kNone.
    u32 DenseIndex(Entity entity) const { return Has(entity) ? m_sparse[entity.GetIndex()] : kNone; }

    // Appends the entity to the dense array and returns its index.
    u32 InsertEntity(Entity entity)
    {
        const u32 index = entity.GetIndex();
        if (index >= m_sparse.size())
        {
            m_sparse.resize(static_cast<usize>(index) + 1, kNone);
        }
        m_sparse[index] = static_cast<u32>(m_entities.size());
        m_entities.push_back(entity);
        return m_sparse[index];
    }

    // Swap-removes the entity; the caller moves its component array the same way.
    void EraseEntity(u32 denseIndex)
    {
        const Entity removed = m_entities[denseIndex];
        const Entity last = m_entities.back();
        m_entities[denseIndex] = last;
        m_sparse[last.GetIndex()] = denseIndex;
        m_sparse[removed.GetIndex()] = kNone;
        m_entities.pop_back();
    }

    void ClearEntities()
    {
        m_entities.clear();
        m_sparse.clear();
    }

private:
    const refl::TypeInfo* m_type;
    std::vector<u32> m_sparse;
    std::vector<Entity> m_entities;
};

template<typename T>
class ComponentPool final : public IComponentPool
{
public:
    using IComponentPool::GetRaw;
    using IComponentPool::IComponentPool;

    template<typename... Args>
    T& Emplace(Entity entity, Args&&... args)
    {
        if (T* existing = TryGet(entity))
        {
            *existing = T(std::forward<Args>(args)...);
            return *existing;
        }
        InsertEntity(entity);
        return m_components.emplace_back(std::forward<Args>(args)...);
    }

    T* TryGet(Entity entity)
    {
        const u32 index = DenseIndex(entity);
        return index != kNone ? &m_components[index] : nullptr;
    }
    const T* TryGet(Entity entity) const { return const_cast<ComponentPool*>(this)->TryGet(entity); }

    // The packed components, in the same order as Entities().
    std::span<T> Components() { return m_components; }
    std::span<const T> Components() const { return m_components; }

    void* AddDefault(Entity entity) override
    {
        if (T* existing = TryGet(entity))
        {
            return existing;
        }
        return &Emplace(entity);
    }

    bool Remove(Entity entity) override
    {
        const u32 index = DenseIndex(entity);
        if (index == kNone)
        {
            return false;
        }
        if (index + 1 != m_components.size())
        {
            m_components[index] = std::move(m_components.back());
        }
        m_components.pop_back();
        EraseEntity(index);
        return true;
    }

    void* GetRaw(Entity entity) override { return TryGet(entity); }

    void Clear() override
    {
        m_components.clear();
        ClearEntities();
    }

private:
    std::vector<T> m_components;
};

// A pool for a component type known only through its TypeInfo (C# script components): the components are
// packed in one buffer, `size` bytes apart, and constructed, copied and destroyed through the TypeInfo.
//
// The layout of a run-time type can change when scripts reload. The pool must be empty when that happens
// (the scripting layer saves the components, clears the pool and loads them back); it picks up the new size
// with its next component.
class DynamicComponentPool final : public IComponentPool
{
public:
    using IComponentPool::GetRaw;
    using IComponentPool::IComponentPool;
    ~DynamicComponentPool() override;

    void* AddDefault(Entity entity) override;
    bool Remove(Entity entity) override;
    void* GetRaw(Entity entity) override;
    void Clear() override;

    // The component at a position in pool order (the same order as Entities()).
    void* At(u32 denseIndex) { return m_data + static_cast<usize>(denseIndex) * m_stride; }

private:
    void Grow();
    void Free();

    u8* m_data = nullptr;
    u32 m_capacity = 0;
    u32 m_stride = 0;
    u32 m_alignment = 1;
};

} // namespace aether
