#include <aether/core/Log.h>
#include <aether/editor/SceneDocument.h>
#include <aether/math/Common.h>

namespace aether::editor
{
namespace
{
constexpr std::string_view kLog = "Editor";
} // namespace

SceneDocument::SceneDocument()
    : m_scene(std::make_unique<Scene>("Untitled"))
{
}

std::string SceneDocument::GetDisplayName() const
{
    if (m_path.empty())
    {
        return "Untitled";
    }
    const std::u8string name = m_path.filename().u8string();
    return std::string(name.begin(), name.end());
}

void SceneDocument::Reset(std::unique_ptr<Scene> scene, fs::Path path)
{
    m_scene = std::move(scene);
    m_path = std::move(path);
    m_undo.Clear();
    m_selection.Clear();
}

void SceneDocument::NewEmpty()
{
    Reset(std::make_unique<Scene>("Untitled"), {});
}

void SceneDocument::NewDefault()
{
    auto scene = std::make_unique<Scene>("Untitled");

    const Entity camera = scene->CreateEntity("Main Camera");
    scene->GetTransform(camera).position = {0.0f, 1.5f, 5.0f};
    scene->GetTransform(camera).rotation = Quat::FromEuler(math::ToRadians(-12.0f), 0.0f, 0.0f);
    scene->Add<Camera>(camera);

    const Entity light = scene->CreateEntity("Directional Light");
    scene->GetTransform(light).position = {0.0f, 3.0f, 0.0f};
    scene->GetTransform(light).rotation =
        Quat::FromEuler(math::ToRadians(-50.0f), math::ToRadians(-30.0f), 0.0f);
    scene->Add<Light>(light);

    const Entity cube = scene->CreateEntity("Cube");
    MeshRenderer& mesh = scene->Add<MeshRenderer>(cube);
    mesh.mesh = AssetRef("builtin/Cube");
    mesh.baseColor = {0.8f, 0.8f, 0.8f, 1.0f};

    Reset(std::move(scene), {});
}

SceneLoadResult SceneDocument::Open(const fs::Path& path)
{
    auto scene = std::make_unique<Scene>();
    SceneLoadResult result = LoadSceneFromFile(*scene, path);
    if (!result.success)
    {
        AE_LOG_ERROR(kLog, "Could not open {}: {}", path.string(), result.error);
        return result;
    }
    for (const std::string& warning : result.warnings)
    {
        AE_LOG_WARN(kLog, "{}: {}", path.filename().string(), warning);
    }
    Reset(std::move(scene), path);
    AE_LOG_INFO(kLog, "Opened {} ({} objects)", path.string(), m_scene->GetEntityCount());
    return result;
}

bool SceneDocument::Save()
{
    return HasPath() && SaveAs(m_path);
}

bool SceneDocument::SaveAs(const fs::Path& path)
{
    if (!SaveSceneToFile(*m_scene, path))
    {
        AE_LOG_ERROR(kLog, "Could not save {}", path.string());
        return false;
    }
    m_path = path;
    m_undo.MarkSaved();
    AE_LOG_INFO(kLog, "Saved {}", path.string());
    return true;
}

void SceneDocument::Execute(std::unique_ptr<ICommand> command)
{
    m_undo.Execute(*m_scene, std::move(command));
    m_selection.Prune(*m_scene);
}

void SceneDocument::Push(std::unique_ptr<ICommand> command)
{
    m_undo.Push(std::move(command));
    m_selection.Prune(*m_scene);
}

bool SceneDocument::Undo()
{
    const bool done = m_undo.Undo(*m_scene);
    m_selection.Prune(*m_scene);
    return done;
}

bool SceneDocument::Redo()
{
    const bool done = m_undo.Redo(*m_scene);
    m_selection.Prune(*m_scene);
    return done;
}

} // namespace aether::editor
