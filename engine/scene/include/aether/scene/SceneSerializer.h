#pragma once

#include <aether/platform/FileSystem.h>
#include <aether/reflection/Serialize.h>
#include <aether/scene/Scene.h>

#include <string>
#include <string_view>
#include <vector>

// Saving and loading scenes as text (see docs/scene-format.md).
//
// A scene file is YAML (the subset in aether/reflection/Yaml.h) made to merge well in Git:
//   - every game object is one entry in a flat list, sorted by its stable ID, so two people adding objects
//     touch different lines;
//   - the hierarchy is stored in the child ("parent: <id>" and its position among its siblings), never as a
//     nested tree or a list of children;
//   - one value per line, numbers in their shortest exact form, components in a fixed order, so saving an
//     unchanged scene gives the same bytes.

namespace aether
{

// Translates Entity fields to and from stable IDs for the serializer, using the objects of one scene.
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

// Bumped when the layout of the file itself changes (component data has its own per-type version).
inline constexpr u32 kSceneFormatVersion = 1;

struct SceneLoadResult
{
    bool success = false;
    std::string error; // why the file could not be read at all (success == false)
    u32 errorLine = 0;
    // Problems that did not stop the load: unknown fields or components, bad values, broken references.
    std::vector<std::string> warnings;
};

std::string SaveSceneToText(const Scene& scene);

// Replaces the contents of `scene`. On failure (the text is not a scene file) the scene is left unchanged.
SceneLoadResult LoadSceneFromText(Scene& scene, std::string_view text);

// Writes through a temporary file, so a crash never leaves half a scene behind.
bool SaveSceneToFile(const Scene& scene, const fs::Path& path);
SceneLoadResult LoadSceneFromFile(Scene& scene, const fs::Path& path);

} // namespace aether
