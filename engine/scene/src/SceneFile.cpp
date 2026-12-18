#include <aether/core/Log.h>
#include <aether/platform/FileSystem.h>
#include <aether/scene/SceneSerializer.h>

#include <format>

namespace aether
{

bool SaveSceneToFile(const Scene& scene, const fs::Path& path)
{
    if (!fs::WriteText(path, SaveSceneToText(scene)))
    {
        AE_LOG_ERROR("Scene", "Could not write the scene file {}", path.string());
        return false;
    }
    return true;
}

SceneLoadResult LoadSceneFromFile(Scene& scene, const fs::Path& path)
{
    const std::optional<std::string> text = fs::ReadText(path);
    if (!text)
    {
        SceneLoadResult result;
        result.error = std::format("could not read {}", path.string());
        return result;
    }
    return LoadSceneFromText(scene, *text);
}

} // namespace aether
