#pragma once

#include <aether/editor/SceneSnapshot.h>
#include <aether/editor/UndoStack.h>

#include <optional>
#include <string>
#include <vector>

// The undoable scene changes the editor makes.

namespace aether::editor
{

// Objects that were created (new, duplicated, pasted). Undo destroys them, redo brings them back with the
// same IDs. Build it after creating the objects and Push() it.
class CreateEntitiesCommand final : public ICommand
{
public:
    CreateEntitiesCommand(std::string name, std::vector<EntitySnapshot> created);
    std::string_view GetName() const override { return m_name; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;

private:
    std::string m_name;
    std::vector<EntitySnapshot> m_snapshots;
};

// Deletes objects with their children. Undo restores them exactly: IDs, hierarchy position and components.
class DestroyEntitiesCommand final : public ICommand
{
public:
    DestroyEntitiesCommand(const Scene& scene, std::span<const Entity> entities);
    std::string_view GetName() const override { return m_name; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool IsEmpty() const { return m_snapshots.empty(); }

private:
    std::string m_name;
    std::vector<EntitySnapshot> m_snapshots;
    std::vector<ComponentSnapshot> m_references; // other objects' components pointing into the deleted ones
};

// Component values before and after an edit, for one or more objects.
struct ComponentChange
{
    EntityId entity;
    refl::TypeId type;
    refl::DataNode before;
    refl::DataNode after;
};

// An edit of component values (Inspector fields, gizmo drags). Usually pushed after the values were already
// changed in place.
class EditComponentsCommand final : public ICommand
{
public:
    // Two commands with the same non-empty `mergeKey` on the same objects merge into one step.
    EditComponentsCommand(std::string name, std::vector<ComponentChange> changes, std::string mergeKey = {});
    std::string_view GetName() const override { return m_name; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool MergeWith(const ICommand& next) override;
    const void* GetClassTag() const override { return &kClassTag; }
    const std::vector<ComponentChange>& GetChanges() const { return m_changes; }

private:
    static constexpr char kClassTag = 0;

    std::string m_name;
    std::vector<ComponentChange> m_changes;
    std::string m_mergeKey;
};

// Adds a component with default values to every object that lacks it.
class AddComponentCommand final : public ICommand
{
public:
    AddComponentCommand(const Scene& scene, std::span<const Entity> entities, refl::TypeId type);
    std::string_view GetName() const override { return m_name; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool IsEmpty() const { return m_entities.empty(); }

private:
    std::string m_name;
    std::vector<EntityId> m_entities;
    refl::TypeId m_type;
};

// Removes a component (never the Transform) from every object that has it.
class RemoveComponentCommand final : public ICommand
{
public:
    RemoveComponentCommand(const Scene& scene, std::span<const Entity> entities, refl::TypeId type);
    std::string_view GetName() const override { return m_name; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool IsEmpty() const { return m_removed.empty(); }

private:
    std::string m_name;
    std::vector<std::pair<EntityId, refl::DataNode>> m_removed;
    refl::TypeId m_type;
};

// Moves objects under a new parent (or to the root), keeping where they are in the world, and optionally in
// front of a given sibling. Objects that would end up inside themselves are left out.
class ReparentCommand final : public ICommand
{
public:
    // `insertBefore` null: at the end of the new parent's children.
    ReparentCommand(const Scene& scene, std::span<const Entity> entities, Entity newParent,
                    Entity insertBefore = {});
    std::string_view GetName() const override { return "Move in Hierarchy"; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;
    bool IsEmpty() const { return m_entries.empty(); }

private:
    struct Entry
    {
        EntityId entity;
        EntityId oldParent;
        u32 oldIndex = 0;
        refl::DataNode oldTransform;
        refl::DataNode newTransform; // filled on the first Do
    };

    std::vector<Entry> m_entries;
    EntityId m_newParent;
    EntityId m_insertBefore;
    bool m_done = false;
};

class RenameCommand final : public ICommand
{
public:
    RenameCommand(EntityId entity, std::string oldName, std::string newName);
    std::string_view GetName() const override { return "Rename"; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;

private:
    EntityId m_entity;
    std::string m_oldName;
    std::string m_newName;
};

// An edit of the scene-wide settings (SceneSettings), pushed after the values were changed in place.
class EditSceneSettingsCommand final : public ICommand
{
public:
    EditSceneSettingsCommand(refl::DataNode before, refl::DataNode after);
    std::string_view GetName() const override { return "Edit Scene Settings"; }
    void Do(Scene& scene) override;
    void Undo(Scene& scene) override;

private:
    refl::DataNode m_before;
    refl::DataNode m_after;
};

// Copies objects with their children and components, giving every copy a new ID. References between the
// copied objects point at the copies; references to other objects stay as they were. Each copy is placed
// right after its original. Returns the copies of `entities` (topmost only).
std::vector<Entity> DuplicateEntities(Scene& scene, std::span<const Entity> entities);

// "Cube" -> "Cube (1)", "Cube (1)" -> "Cube (2)": a name no sibling of `parent` uses yet.
std::string MakeUniqueName(const Scene& scene, Entity parent, std::string_view name);

} // namespace aether::editor
