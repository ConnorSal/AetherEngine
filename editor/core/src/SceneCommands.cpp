#include <aether/editor/SceneCommands.h>
#include <aether/reflection/Serialize.h>

#include <algorithm>
#include <charconv>
#include <format>
#include <unordered_set>

namespace aether::editor
{
namespace
{

std::string CountedName(std::string_view singular, usize count)
{
    return count == 1 ? std::string(singular) : std::format("{} ({} objects)", singular, count);
}

std::string_view TypeName(refl::TypeId type)
{
    const ComponentType* info = ComponentRegistry::Global().Find(type);
    return info ? std::string_view(info->info->name) : std::string_view("Component");
}

} // namespace

// CreateEntitiesCommand -------------------------------------------------------------------------------------

CreateEntitiesCommand::CreateEntitiesCommand(std::string name, std::vector<EntitySnapshot> created)
    : m_name(std::move(name))
    , m_snapshots(std::move(created))
{
}

void CreateEntitiesCommand::Do(Scene& scene)
{
    RestoreSnapshots(scene, m_snapshots);
}

void CreateEntitiesCommand::Undo(Scene& scene)
{
    DestroySnapshotRoots(scene, m_snapshots);
}

// DestroyEntitiesCommand ------------------------------------------------------------------------------------

DestroyEntitiesCommand::DestroyEntitiesCommand(const Scene& scene, std::span<const Entity> entities)
{
    const std::vector<Entity> roots = GetTopmost(scene, entities);
    m_snapshots = CaptureSubtrees(scene, roots);
    m_name = roots.size() == 1 ? std::format("Delete {}", scene.GetEntityName(roots[0]))
                               : CountedName("Delete", roots.size());
}

void DestroyEntitiesCommand::Do(Scene& scene)
{
    m_references = CaptureReferencesTo(scene, m_snapshots);
    DestroySnapshotRoots(scene, m_snapshots);
}

void DestroyEntitiesCommand::Undo(Scene& scene)
{
    RestoreSnapshots(scene, m_snapshots);
    for (const ComponentSnapshot& reference : m_references)
    {
        RestoreComponent(scene, scene.FindById(reference.entity), reference.type, reference.data);
    }
}

// EditComponentsCommand -------------------------------------------------------------------------------------

EditComponentsCommand::EditComponentsCommand(std::string name, std::vector<ComponentChange> changes,
                                             std::string mergeKey)
    : m_name(std::move(name))
    , m_changes(std::move(changes))
    , m_mergeKey(std::move(mergeKey))
{
}

void EditComponentsCommand::Do(Scene& scene)
{
    for (const ComponentChange& change : m_changes)
    {
        RestoreComponent(scene, scene.FindById(change.entity), change.type, change.after);
    }
}

void EditComponentsCommand::Undo(Scene& scene)
{
    for (const ComponentChange& change : m_changes)
    {
        RestoreComponent(scene, scene.FindById(change.entity), change.type, change.before);
    }
}

bool EditComponentsCommand::MergeWith(const ICommand& next)
{
    if (next.GetClassTag() != &kClassTag)
    {
        return false;
    }
    const auto* other = static_cast<const EditComponentsCommand*>(&next);
    if (m_mergeKey.empty() || other->m_mergeKey != m_mergeKey || other->m_changes.size() != m_changes.size())
    {
        return false;
    }
    for (usize i = 0; i < m_changes.size(); ++i)
    {
        if (m_changes[i].entity != other->m_changes[i].entity ||
            m_changes[i].type != other->m_changes[i].type)
        {
            return false;
        }
    }
    for (usize i = 0; i < m_changes.size(); ++i)
    {
        m_changes[i].after = other->m_changes[i].after;
    }
    return true;
}

// AddComponentCommand ---------------------------------------------------------------------------------------

AddComponentCommand::AddComponentCommand(const Scene& scene, std::span<const Entity> entities,
                                         refl::TypeId type)
    : m_name(std::format("Add {}", TypeName(type)))
    , m_type(type)
{
    for (const Entity entity : entities)
    {
        const IComponentPool* pool = scene.FindPool(type);
        if (scene.IsAlive(entity) && !(pool && pool->Has(entity)))
        {
            m_entities.push_back(scene.GetId(entity));
        }
    }
}

void AddComponentCommand::Do(Scene& scene)
{
    for (const EntityId id : m_entities)
    {
        if (const Entity entity = scene.FindById(id))
        {
            scene.AddComponent(entity, m_type);
        }
    }
}

void AddComponentCommand::Undo(Scene& scene)
{
    for (const EntityId id : m_entities)
    {
        scene.RemoveComponent(scene.FindById(id), m_type);
    }
}

// RemoveComponentCommand ------------------------------------------------------------------------------------

RemoveComponentCommand::RemoveComponentCommand(const Scene& scene, std::span<const Entity> entities,
                                               refl::TypeId type)
    : m_name(std::format("Remove {}", TypeName(type)))
    , m_type(type)
{
    if (type == refl::TypeIdOf<Transform>())
    {
        return; // every object keeps its Transform
    }
    for (const Entity entity : entities)
    {
        refl::DataNode data = CaptureComponent(scene, entity, type);
        if (!data.IsNull())
        {
            m_removed.emplace_back(scene.GetId(entity), std::move(data));
        }
    }
}

void RemoveComponentCommand::Do(Scene& scene)
{
    for (const auto& [id, data] : m_removed)
    {
        scene.RemoveComponent(scene.FindById(id), m_type);
    }
}

void RemoveComponentCommand::Undo(Scene& scene)
{
    for (const auto& [id, data] : m_removed)
    {
        RestoreComponent(scene, scene.FindById(id), m_type, data);
    }
}

// ReparentCommand -------------------------------------------------------------------------------------------

ReparentCommand::ReparentCommand(const Scene& scene, std::span<const Entity> entities, Entity newParent,
                                 Entity insertBefore)
    : m_newParent(scene.GetId(newParent))
    , m_insertBefore(scene.GetId(insertBefore))
{
    const refl::TypeId transform = refl::TypeIdOf<Transform>();
    for (const Entity entity : GetTopmost(scene, entities))
    {
        if (entity == newParent || (newParent && scene.IsDescendantOf(newParent, entity)) ||
            entity == insertBefore)
        {
            continue; // can't go inside itself
        }
        Entry entry;
        entry.entity = scene.GetId(entity);
        entry.oldParent = scene.GetId(scene.GetParent(entity));
        entry.oldIndex = scene.GetSiblingIndex(entity);
        entry.oldTransform = CaptureComponent(scene, entity, transform);
        m_entries.push_back(std::move(entry));
    }
}

void ReparentCommand::Do(Scene& scene)
{
    const refl::TypeId transform = refl::TypeIdOf<Transform>();
    const Entity parent = scene.FindById(m_newParent);
    for (Entry& entry : m_entries)
    {
        const Entity entity = scene.FindById(entry.entity);
        if (!entity)
        {
            continue;
        }
        scene.SetParent(entity, parent, true);
        if (const Entity before = scene.FindById(m_insertBefore); before && scene.GetParent(before) == parent)
        {
            scene.SetSiblingIndex(entity, scene.GetSiblingIndex(before));
        }
        if (m_done)
        {
            RestoreComponent(scene, entity, transform,
                             entry.newTransform); // the exact values of the first time
        }
        else
        {
            entry.newTransform = CaptureComponent(scene, entity, transform);
        }
    }
    m_done = true;
}

void ReparentCommand::Undo(Scene& scene)
{
    const refl::TypeId transform = refl::TypeIdOf<Transform>();
    // Back in increasing order of their old positions, so each lands where it was.
    std::vector<const Entry*> order;
    for (const Entry& entry : m_entries)
    {
        order.push_back(&entry);
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const Entry* a, const Entry* b) { return a->oldIndex < b->oldIndex; });
    for (const Entry* entry : order)
    {
        const Entity entity = scene.FindById(entry->entity);
        if (!entity)
        {
            continue;
        }
        scene.SetParent(entity, scene.FindById(entry->oldParent), false);
        scene.SetSiblingIndex(entity, entry->oldIndex);
        RestoreComponent(scene, entity, transform, entry->oldTransform);
    }
}

// RenameCommand ---------------------------------------------------------------------------------------------

RenameCommand::RenameCommand(EntityId entity, std::string oldName, std::string newName)
    : m_entity(entity)
    , m_oldName(std::move(oldName))
    , m_newName(std::move(newName))
{
}

void RenameCommand::Do(Scene& scene)
{
    if (const Entity entity = scene.FindById(m_entity))
    {
        scene.SetEntityName(entity, m_newName);
    }
}

void RenameCommand::Undo(Scene& scene)
{
    if (const Entity entity = scene.FindById(m_entity))
    {
        scene.SetEntityName(entity, m_oldName);
    }
}

// EditSceneSettingsCommand ----------------------------------------------------------------------------------

EditSceneSettingsCommand::EditSceneSettingsCommand(refl::DataNode before, refl::DataNode after)
    : m_before(std::move(before))
    , m_after(std::move(after))
{
}

void EditSceneSettingsCommand::Do(Scene& scene)
{
    scene.GetSettings() = SceneSettings{};
    refl::Deserialize(scene.GetSettings(), m_after);
}

void EditSceneSettingsCommand::Undo(Scene& scene)
{
    scene.GetSettings() = SceneSettings{};
    refl::Deserialize(scene.GetSettings(), m_before);
}

// Duplicating -----------------------------------------------------------------------------------------------

std::vector<Entity> DuplicateEntities(Scene& scene, std::span<const Entity> entities)
{
    const std::vector<Entity> roots = GetTopmost(scene, entities);
    std::vector<Entity> copies;
    for (const Entity root : roots)
    {
        const Entity rootArray[] = {root};
        std::vector<EntitySnapshot> snapshots = CaptureSubtrees(scene, rootArray);
        if (snapshots.empty())
        {
            continue;
        }
        IdRemap remap;
        for (const EntitySnapshot& snapshot : snapshots)
        {
            EntityId id = EntityId::Generate();
            while (scene.FindById(id))
            {
                id = EntityId::Generate();
            }
            remap[snapshot.id.value] = id;
        }
        snapshots[0].name = MakeUniqueName(scene, scene.GetParent(root), snapshots[0].name);
        snapshots[0].siblingIndex = scene.GetSiblingIndex(root) + 1;
        const std::vector<Entity> created = RestoreSnapshots(scene, snapshots, &remap);
        if (!created.empty() && created[0])
        {
            copies.push_back(created[0]);
        }
    }
    return copies;
}

std::string MakeUniqueName(const Scene& scene, Entity parent, std::string_view name)
{
    // Split "Cube (3)" into "Cube" and 3.
    std::string_view base = name;
    if (base.size() >= 4 && base.back() == ')')
    {
        const usize open = base.rfind(" (");
        if (open != std::string_view::npos)
        {
            const std::string_view digits = base.substr(open + 2, base.size() - open - 3);
            int value = 0;
            const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
            if (!digits.empty() && error == std::errc() && end == digits.data() + digits.size())
            {
                base = base.substr(0, open);
            }
        }
    }

    std::unordered_set<std::string> taken;
    scene.ForEachChild(parent, [&](Entity child) { taken.insert(scene.GetEntityName(child)); });
    for (u32 n = 1;; ++n)
    {
        std::string candidate = std::format("{} ({})", base, n);
        if (!taken.contains(candidate))
        {
            return candidate;
        }
    }
}

} // namespace aether::editor
