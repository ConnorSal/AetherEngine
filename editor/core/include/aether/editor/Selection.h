#pragma once

#include <aether/scene/Scene.h>

#include <span>
#include <vector>

namespace aether::editor
{

// The selected game objects, by stable ID, in the order they were selected. The last one is the primary
// selection: the Inspector shows its values and the gizmo sits on it.
class Selection
{
public:
    void Clear();
    // Selects only `id`.
    void Set(EntityId id);
    void Set(std::span<const EntityId> ids);
    // Adds `id` (or makes it the primary selection if it is already selected).
    void Add(EntityId id);
    void Remove(EntityId id);
    void Toggle(EntityId id);

    bool Contains(EntityId id) const;
    bool Empty() const { return m_ids.empty(); }
    usize Size() const { return m_ids.size(); }
    EntityId GetPrimary() const { return m_ids.empty() ? EntityId{} : m_ids.back(); }
    std::span<const EntityId> GetIds() const { return m_ids; }

    // The selected objects that exist in `scene`, in selection order.
    std::vector<Entity> Resolve(const Scene& scene) const;
    // Forgets objects that no longer exist (after undo or delete).
    void Prune(const Scene& scene);

    // Goes up whenever the selection changes.
    u64 GetVersion() const { return m_version; }

private:
    std::vector<EntityId> m_ids;
    u64 m_version = 0;
};

} // namespace aether::editor
