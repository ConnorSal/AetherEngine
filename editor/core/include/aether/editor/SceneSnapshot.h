#pragma once

#include <aether/reflection/DataNode.h>
#include <aether/reflection/TypeId.h>
#include <aether/scene/Scene.h>

#include <span>
#include <unordered_map>
#include <vector>

// Copies of game objects as data, for undo (a deleted object comes back with its ID, name, place in the
// hierarchy and components) and for duplicating. Components are kept as DataNodes, the same form scene files
// use, so references between objects are kept as stable IDs and survive the objects being recreated.

namespace aether::editor
{

struct EntitySnapshot
{
    EntityId id;
    std::string name;
    EntityId parent;                                       // invalid for a root object
    u32 siblingIndex = 0;                                  // position among its siblings
    refl::DataNode components = refl::DataNode::MakeMap(); // type name -> data, Transform first
    refl::DataNode unknownComponents;                      // kept from loading, Null when there are none
};

// Every object in the subtrees of `roots`, parents before children. Roots inside another root's subtree are
// only taken once.
std::vector<EntitySnapshot> CaptureSubtrees(const Scene& scene, std::span<const Entity> roots);

// Maps old stable IDs to new ones while restoring (duplicating). References to objects outside the map keep
// pointing at the original objects.
using IdRemap = std::unordered_map<u64, EntityId>;

// Recreates the objects of CaptureSubtrees() with their IDs (or the IDs from `remap`), names, parents,
// sibling positions and components. Returns the created objects in snapshot order; objects whose ID is
// already taken are skipped.
std::vector<Entity> RestoreSnapshots(Scene& scene, std::span<const EntitySnapshot> snapshots,
                                     const IdRemap* remap = nullptr);

// Destroys the root objects of a snapshot list (the objects without a parent in the list), which destroys
// their children too.
void DestroySnapshotRoots(Scene& scene, std::span<const EntitySnapshot> snapshots);

// Components of other objects that point at the objects of `snapshots` (by an Entity field, also inside
// lists and nested structs), as data. Destroying the objects leaves those references dangling; restoring this
// data after the objects come back makes them point at the restored objects again.
std::vector<struct ComponentSnapshot> CaptureReferencesTo(const Scene& scene,
                                                          std::span<const EntitySnapshot> snapshots);

struct ComponentSnapshot
{
    EntityId entity;
    refl::TypeId type;
    refl::DataNode data;
};

// One component as data. Null if the object has no such component.
refl::DataNode CaptureComponent(const Scene& scene, Entity entity, refl::TypeId type);
// Resets the component to its default values and reads `data` into it (adding the component if missing).
void RestoreComponent(Scene& scene, Entity entity, refl::TypeId type, const refl::DataNode& data);

// The objects of `selection` that are not inside the subtree of another object of `selection`: the ones to
// delete, duplicate or move when several are selected. Keeps the order of `selection`.
std::vector<Entity> GetTopmost(const Scene& scene, std::span<const Entity> selection);

} // namespace aether::editor
