#pragma once

#include <aether/core/LogSinks.h>
#include <aether/editor/EditorCamera.h>
#include <aether/editor/Gizmo.h>
#include <aether/editor/SceneCommands.h>
#include <aether/editor/SceneDocument.h>
#include <aether/editor/SceneViewTools.h>
#include <aether/platform/Platform.h>
#include <aether/render/Renderer.h>
#include <aether/scenerender/SceneRenderer.h>

#include <imgui.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace aether
{
class ScriptEngine;
}

namespace aether::editor
{

// What the editor needs from the application. Everything but the scene may be missing (headless tests).
struct EditorServices
{
    IPlatform* platform = nullptr;
    IWindow* window = nullptr;
    render::Renderer* renderer = nullptr;
    SceneRenderer* sceneRenderer = nullptr;
    std::shared_ptr<RingBufferLogSink> log;
    fs::Path defaultSceneFolder;     // where Open and Save As dialogs start
    ScriptEngine* scripts = nullptr; // C# scripts (null when scripting is not built or did not start)
};

// The editor's user interface: docked Hierarchy, Inspector, Scene view and Console panels, the main menu,
// shortcuts, and the open scene. Drawn with Dear ImGui each frame between ImGui::NewFrame() and
// ImGui::Render().
class Editor
{
public:
    explicit Editor(EditorServices services);
    ~Editor();
    Editor(const Editor&) = delete;
    Editor& operator=(const Editor&) = delete;

    SceneDocument& GetDocument() { return m_document; }
    Scene& GetScene() { return m_document.GetScene(); }

    // Builds this frame's UI.
    void DrawUi(f64 deltaSeconds);
    // Renders the scene for the Scene view (call after DrawUi, before Renderer::RenderFrame).
    void SubmitScene();

    // The window's close button: asks about unsaved changes first. True when the editor may close now.
    bool RequestQuit();
    bool WantsToQuit() const { return m_quitConfirmed; }

    // Opens a scene file now (no unsaved-changes prompt).
    bool OpenScene(const fs::Path& path);

    // Edits
    // ---------------------------------------------------------------------------------------------------
    enum class CreateKind : u8
    {
        Empty,
        Cube,
        Sphere,
        Plane,
        Camera,
        DirectionalLight,
        PointLight,
        SpotLight,
        Sprite,
    };
    // Creates an object (as a child of `parent` when given), selects it and records the step.
    Entity CreateObject(CreateKind kind, Entity parent = {});
    void DeleteSelection();
    void DuplicateSelection();
    void FrameSelection();
    void BeginRename(EntityId id)
    {
        m_renaming = id;
        m_renameFocus = true;
    }
    void Undo();
    void Redo();

    const char* GetTitle() const;

    // Script types are about to change (hot reload). Called by the script engine's reload callbacks.
    void OnScriptsReloading();

private:
    friend class HierarchyPanel;
    friend class InspectorPanel;
    friend class SceneViewPanel;
    friend class ConsolePanel;

    enum class PendingAction : u8
    {
        None,
        NewScene,
        OpenScene,
        Quit,
    };

    void DrawMainMenu();
    void DrawScriptsMenu();
    void DrawDockSpace();
    void BuildDefaultLayout(ImGuiID dockspace);
    void DrawUnsavedChangesPopup();
    void DrawHelpPopup();
    void HandleShortcuts();
    void PollFileDialog();

    // File actions; NewScene, OpenScene and Quit first ask about unsaved changes.
    void RequestAction(PendingAction action);
    void RunAction(PendingAction action);
    // Saves, asking for a file when the scene has none yet. `then` runs once the scene was saved.
    void Save(PendingAction then = PendingAction::None);
    void SaveAs(PendingAction then = PendingAction::None);
    void ShowOpenDialog();

    MeshBoundsLookup GetMeshBoundsLookup() const;
    std::vector<Entity> GetSelectedEntities() const
    {
        return m_document.GetSelection().Resolve(m_document.GetScene());
    }

    EditorServices m_services;
    SceneDocument m_document;

    std::unique_ptr<class HierarchyPanel> m_hierarchy;
    std::unique_ptr<class InspectorPanel> m_inspector;
    std::unique_ptr<class SceneViewPanel> m_sceneView;
    std::unique_ptr<class ConsolePanel> m_console;

    bool m_layoutBuilt = false;
    bool m_resetLayout = false;
    bool m_showHelp = false;
    bool m_showDemo = false;

    // Rename in the Hierarchy.
    EntityId m_renaming;
    bool m_renameFocus = false;

    // Unsaved-changes prompt and file dialogs.
    PendingAction m_prompting = PendingAction::None;
    bool m_openPromptPopup = false;
    struct DialogResult
    {
        std::mutex mutex;
        bool done = false;
        std::optional<fs::Path> path;
    };
    std::shared_ptr<DialogResult> m_dialog;
    bool m_dialogIsSave = false;
    PendingAction m_afterDialog = PendingAction::None;
    bool m_quitConfirmed = false;

    mutable std::string m_title;
    f64 m_fpsTimer = 0.0;
    u32 m_fpsFrames = 0;
    f32 m_fps = 0.0f;
};

} // namespace aether::editor
