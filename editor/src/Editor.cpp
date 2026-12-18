#include "Editor.h"

#include <aether/core/Log.h>
#include <aether/math/Common.h>
#include <aether/scene/Components.h>

#include "Panels.h"
#if defined(AETHER_HAS_SCRIPTING)
#    include <aether/scripting/ScriptEngine.h>
#endif
#include <imgui_internal.h> // DockBuilder

#include <format>

namespace aether::editor
{
namespace
{

constexpr std::string_view kLog = "Editor";

const char* CreateKindName(Editor::CreateKind kind)
{
    switch (kind)
    {
    case Editor::CreateKind::Empty:
        return "GameObject";
    case Editor::CreateKind::Cube:
        return "Cube";
    case Editor::CreateKind::Sphere:
        return "Sphere";
    case Editor::CreateKind::Plane:
        return "Plane";
    case Editor::CreateKind::Camera:
        return "Camera";
    case Editor::CreateKind::DirectionalLight:
        return "Directional Light";
    case Editor::CreateKind::PointLight:
        return "Point Light";
    case Editor::CreateKind::SpotLight:
        return "Spot Light";
    case Editor::CreateKind::Sprite:
        return "Sprite";
    }
    return "GameObject";
}

} // namespace

Editor::Editor(EditorServices services)
    : m_services(std::move(services))
{
    m_hierarchy = std::make_unique<HierarchyPanel>(*this);
    m_inspector = std::make_unique<InspectorPanel>(*this);
    m_sceneView = std::make_unique<SceneViewPanel>(*this);
    m_console = std::make_unique<ConsolePanel>(*this);
    m_assetBrowser = std::make_unique<AssetBrowserPanel>(*this);
    m_document.NewDefault();
}

Editor::~Editor() = default;

const char* Editor::GetTitle() const
{
    m_title = std::format("{}{} - AetherEditor - {:.0f} FPS", m_document.GetDisplayName(),
                          m_document.IsDirty() ? "*" : "", m_fps);
    return m_title.c_str();
}

MeshBoundsLookup Editor::GetMeshBoundsLookup() const
{
    SceneRenderer* sceneRenderer = m_services.sceneRenderer;
    return [sceneRenderer](const AssetRef& mesh) -> std::optional<Aabb>
    {
        if (sceneRenderer)
        {
            if (const std::optional<render::MeshBounds> bounds = sceneRenderer->FindMeshBounds(mesh))
            {
                return Aabb{bounds->min, bounds->max};
            }
            return std::nullopt;
        }
        // Without a renderer (tests) the built-in meshes still have their known sizes.
        if (mesh.guid == builtin::kCube || mesh.guid == builtin::kSphere)
        {
            return Aabb{{-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f}};
        }
        if (mesh.guid == builtin::kPlane)
        {
            return Aabb{{-0.5f, 0.0f, -0.5f}, {0.5f, 0.0f, 0.5f}};
        }
        return std::nullopt;
    };
}

// Frame -----------------------------------------------------------------------------------------------------

void Editor::DrawUi(f64 deltaSeconds)
{
    m_fpsTimer += deltaSeconds;
    ++m_fpsFrames;
    if (m_fpsTimer >= 0.5)
    {
        m_fps = static_cast<f32>(m_fpsFrames / m_fpsTimer);
        m_fpsTimer = 0.0;
        m_fpsFrames = 0;
    }

    PollFileDialog();
    // Undo or a load may have removed objects: keep the selection to what exists, and the transforms fresh
    // for picking and gizmos.
    m_document.GetSelection().Prune(m_document.GetScene());
    m_document.GetScene().UpdateWorldTransforms();
    // Selecting objects ends showing an asset in the Inspector.
    if (m_selectedAsset && m_document.GetSelection().GetVersion() != m_assetSelectionVersion &&
        !m_document.GetSelection().Empty())
    {
        m_selectedAsset = {};
    }

    DrawMainMenu();
    DrawDockSpace();
    m_sceneView->Draw();
    m_hierarchy->Draw();
    m_inspector->Draw();
    m_assetBrowser->Draw();
    m_console->Draw();
    HandleShortcuts();
    DrawUnsavedChangesPopup();
    DrawHelpPopup();
    if (m_showDemo)
    {
        ImGui::ShowDemoWindow(&m_showDemo);
    }
}

void Editor::SubmitScene()
{
    m_sceneView->Submit();
}

void Editor::DrawDockSpace()
{
    const ImGuiID dockspace =
        ImGui::DockSpaceOverViewport(ImGui::GetID("EditorDockSpace"), ImGui::GetMainViewport());
    if (!m_layoutBuilt || m_resetLayout)
    {
        // Build the default layout the first time (when imgui.ini has none) or on Window > Reset Layout.
        const ImGuiDockNode* node = ImGui::DockBuilderGetNode(dockspace);
        if (m_resetLayout || !node || !node->IsSplitNode())
        {
            BuildDefaultLayout(dockspace);
        }
        m_layoutBuilt = true;
        m_resetLayout = false;
    }
}

void Editor::BuildDefaultLayout(ImGuiID dockspace)
{
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(dockspace);
    ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspace, viewport->WorkSize);

    ImGuiID center = dockspace;
    const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.18f, nullptr, &center);
    const ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, nullptr, &center);
    const ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.26f, nullptr, &center);
    ImGui::DockBuilderDockWindow(kHierarchyWindow, left);
    ImGui::DockBuilderDockWindow(kInspectorWindow, right);
    ImGui::DockBuilderDockWindow(kConsoleWindow, bottom);
    ImGui::DockBuilderDockWindow(kAssetsWindow, bottom); // in front of the Console
    ImGui::DockBuilderDockWindow(kSceneWindow, center);
    ImGui::DockBuilderFinish(dockspace);
}

void Editor::DrawMainMenu()
{
    if (!ImGui::BeginMainMenuBar())
    {
        return;
    }
    UndoStack& undo = m_document.GetUndo();
    const bool hasSelection = !m_document.GetSelection().Empty();

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("New Scene", "Ctrl+N"))
        {
            RequestAction(PendingAction::NewScene);
        }
        if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
        {
            RequestAction(PendingAction::OpenScene);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Save", "Ctrl+S"))
        {
            Save();
        }
        if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S"))
        {
            SaveAs();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Open Project...", nullptr, false, static_cast<bool>(m_services.openProject)))
        {
            ShowOpenProjectDialog();
        }
        if (m_services.assets && m_services.assets->IsOpen())
        {
            ImGui::TextDisabled("Project: %s", m_services.assets->GetProjectRoot().string().c_str());
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit", "Alt+F4"))
        {
            RequestQuit();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Edit"))
    {
        const std::string undoLabel = undo.CanUndo() ? std::format("Undo {}", undo.GetUndoName()) : "Undo";
        const std::string redoLabel = undo.CanRedo() ? std::format("Redo {}", undo.GetRedoName()) : "Redo";
        if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, undo.CanUndo()))
        {
            Undo();
        }
        if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, undo.CanRedo()))
        {
            Redo();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, hasSelection))
        {
            DuplicateSelection();
        }
        if (ImGui::MenuItem("Delete", "Delete", false, hasSelection))
        {
            DeleteSelection();
        }
        if (ImGui::MenuItem("Rename", "F2", false, m_document.GetSelection().Size() == 1))
        {
            BeginRename(m_document.GetSelection().GetPrimary());
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Select All", "Ctrl+A"))
        {
            std::vector<EntityId> all;
            m_document.GetScene().ForEachEntity([&](Entity e)
                                                { all.push_back(m_document.GetScene().GetId(e)); });
            m_document.GetSelection().Set(all);
        }
        if (ImGui::MenuItem("Frame Selected", "F", false, hasSelection))
        {
            FrameSelection();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("GameObject"))
    {
        const auto item = [&](const char* label, CreateKind kind)
        {
            if (ImGui::MenuItem(label))
            {
                CreateObject(kind);
            }
        };
        item("Create Empty", CreateKind::Empty);
        if (ImGui::BeginMenu("3D Object"))
        {
            item("Cube", CreateKind::Cube);
            item("Sphere", CreateKind::Sphere);
            item("Plane", CreateKind::Plane);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Light"))
        {
            item("Directional Light", CreateKind::DirectionalLight);
            item("Point Light", CreateKind::PointLight);
            item("Spot Light", CreateKind::SpotLight);
            ImGui::EndMenu();
        }
        item("Camera", CreateKind::Camera);
        item("2D Sprite", CreateKind::Sprite);
        ImGui::EndMenu();
    }
    DrawScriptsMenu();
    if (ImGui::BeginMenu("Window"))
    {
        if (ImGui::MenuItem("Reset Layout"))
        {
            m_resetLayout = true;
        }
        ImGui::MenuItem("ImGui Demo", nullptr, &m_showDemo);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Help"))
    {
        if (ImGui::MenuItem("Controls and Shortcuts", "F1"))
        {
            m_showHelp = true;
        }
        ImGui::EndMenu();
    }

    // Right side: imports in progress, the scene's file and the frame rate.
    std::string importing;
    if (m_services.assets && m_services.assets->IsImporting())
    {
        importing = std::format("Importing {} assets...   ", m_services.assets->GetPendingImportCount());
    }
    const std::string status =
        std::format("{}{}{}   {} objects   {:.0f} FPS", importing, m_document.GetDisplayName(),
                    m_document.IsDirty() ? " (unsaved)" : "", m_document.GetScene().GetEntityCount(), m_fps);
    const f32 width = ImGui::CalcTextSize(status.c_str()).x;
    ImGui::SameLine(ImGui::GetWindowWidth() - width - ImGui::GetStyle().ItemSpacing.x * 2.0f);
    ImGui::TextDisabled("%s", status.c_str());
    ImGui::EndMainMenuBar();
}

void Editor::DrawScriptsMenu()
{
    if (!ImGui::BeginMenu("Scripts"))
    {
        return;
    }
#if defined(AETHER_HAS_SCRIPTING)
    ScriptEngine* scripts = m_services.scripts;
    if (!scripts || !scripts->IsInitialized())
    {
        ImGui::TextDisabled("C# scripting did not start; the Console says why.");
        ImGui::EndMenu();
        return;
    }
    if (ImGui::MenuItem("Reload Scripts", "Ctrl+R"))
    {
        scripts->ReloadAll();
    }
    ImGui::Separator();
    const std::vector<ScriptTypeInfo> types = scripts->GetScriptTypes();
    ImGui::TextDisabled("%u script components from %u assemblies", static_cast<u32>(types.size()),
                        scripts->GetAssemblyCount());
    for (const ScriptTypeInfo& type : types)
    {
        ImGui::TextDisabled("  %s  (%s)", type.name.c_str(), type.assembly.c_str());
    }
    ImGui::Separator();
    ImGui::TextDisabled("Folder: %s", scripts->GetScriptsDirectory().string().c_str());
    ImGui::TextDisabled("Run 'dotnet build' on a script project: the editor reloads it.");
#else
    ImGui::TextDisabled("This build has no C# scripting (AETHER_BUILD_SCRIPTING is OFF).");
#endif
    ImGui::EndMenu();
}

void Editor::OnScriptsReloading()
{
    if (m_inspector)
    {
        m_inspector->OnTypesChanging();
    }
}

void Editor::HandleShortcuts()
{
    const ImGuiInputFlags global = ImGuiInputFlags_RouteGlobal;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z, global))
    {
        Undo();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y, global) ||
        ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z, global))
    {
        Redo();
    }
#if defined(AETHER_HAS_SCRIPTING)
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_R, global) && m_services.scripts &&
        m_services.scripts->IsInitialized())
    {
        m_services.scripts->ReloadAll();
    }
#endif
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, global))
    {
        Save();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, global))
    {
        SaveAs();
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, global))
    {
        RequestAction(PendingAction::NewScene);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, global))
    {
        RequestAction(PendingAction::OpenScene);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D, global))
    {
        DuplicateSelection();
    }
    if (ImGui::Shortcut(ImGuiKey_F1, global))
    {
        m_showHelp = true;
    }

    // Single keys only when no text field is being typed in and the Scene view isn't flying with WASD.
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || m_sceneView->IsNavigating() || io.KeyCtrl || io.KeyAlt)
    {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
    {
        DeleteSelection();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F2, false) && m_document.GetSelection().Size() == 1)
    {
        BeginRename(m_document.GetSelection().GetPrimary());
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F, false))
    {
        FrameSelection();
    }
    Gizmo& gizmo = m_sceneView->GetGizmo();
    if (!gizmo.IsActive())
    {
        if (ImGui::IsKeyPressed(ImGuiKey_W, false))
        {
            gizmo.mode = GizmoMode::Translate;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_E, false))
        {
            gizmo.mode = GizmoMode::Rotate;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_R, false))
        {
            gizmo.mode = GizmoMode::Scale;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_X, false))
        {
            gizmo.space = gizmo.space == GizmoSpace::World ? GizmoSpace::Local : GizmoSpace::World;
        }
    }
}

void Editor::DrawHelpPopup()
{
    if (m_showHelp)
    {
        ImGui::OpenPopup("Controls and Shortcuts");
        m_showHelp = false;
    }
    ImGui::SetNextWindowSize(ImVec2(560.0f * ImGui::GetStyle().FontScaleDpi, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal("Controls and Shortcuts", nullptr, ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }
    static constexpr const char* kRows[][2] = {
        {"Right mouse drag (Scene)", "Look around"},
        {"Right mouse + W A S D, Q E", "Fly (hold Shift to go faster)"},
        {"Middle mouse drag", "Pan"},
        {"Alt + left mouse drag", "Orbit around the pivot"},
        {"Mouse wheel", "Zoom (with right mouse held: fly speed)"},
        {"F", "Frame the selection"},
        {"Left click", "Select (Ctrl: add or remove)"},
        {"W / E / R", "Move / Rotate / Scale gizmo"},
        {"X", "Gizmo in world or local axes"},
        {"Ctrl while dragging a gizmo", "Snap (0.5 units, 15 degrees, 0.1 scale)"},
        {"Ctrl+Z / Ctrl+Y", "Undo / Redo"},
        {"Ctrl+D", "Duplicate"},
        {"Delete", "Delete"},
        {"F2", "Rename"},
        {"Ctrl+N / Ctrl+O / Ctrl+S", "New / Open / Save scene"},
        {"Drag in the Hierarchy", "Re-parent or reorder"},
        {"Drag a model from Assets", "Into the Scene view or Hierarchy to place it"},
        {"Drag a material or texture", "Onto an object in the Scene view, or onto a field"},
        {"Ctrl+R", "Reload C# scripts (they also reload by themselves after dotnet build)"},
    };
    if (ImGui::BeginTable("controls", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV))
    {
        for (const auto& row : kRows)
        {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row[0]);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(row[1]);
        }
        ImGui::EndTable();
    }
    if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// Edits -----------------------------------------------------------------------------------------------------

Entity Editor::CreateObject(CreateKind kind, Entity parent)
{
    m_inspector->CommitEdit();
    Scene& scene = m_document.GetScene();
    if (parent && !scene.IsAlive(parent))
    {
        parent = {};
    }
    const std::string name = scene.FindByName(CreateKindName(kind))
                                 ? MakeUniqueName(scene, parent, CreateKindName(kind))
                                 : CreateKindName(kind);
    const Entity entity = scene.CreateEntity(name, parent);

    // New 3D objects appear in front of the Scene view camera, a few units away (at the parent's origin for
    // children).
    if (!parent && kind != CreateKind::Sprite)
    {
        const EditorCamera& camera = m_sceneView->GetCamera();
        scene.GetTransform(entity).position = camera.GetPivot();
    }
    switch (kind)
    {
    case CreateKind::Empty:
        break;
    case CreateKind::Cube:
    case CreateKind::Sphere:
    case CreateKind::Plane:
    {
        MeshRenderer& mesh = scene.Add<MeshRenderer>(entity);
        mesh.mesh = AssetRef(kind == CreateKind::Cube     ? builtin::kCube
                             : kind == CreateKind::Sphere ? builtin::kSphere
                                                          : builtin::kPlane);
        mesh.baseColor = {0.8f, 0.8f, 0.8f, 1.0f};
        if (kind == CreateKind::Plane)
        {
            scene.GetTransform(entity).scale = {10.0f, 1.0f, 10.0f};
        }
        break;
    }
    case CreateKind::Camera:
        scene.Add<Camera>(entity);
        break;
    case CreateKind::DirectionalLight:
        scene.Add<Light>(entity).type = LightType::Directional;
        scene.GetTransform(entity).rotation =
            Quat::FromEuler(math::ToRadians(-50.0f), math::ToRadians(-30.0f), 0.0f);
        break;
    case CreateKind::PointLight:
        scene.Add<Light>(entity).type = LightType::Point;
        break;
    case CreateKind::SpotLight:
        scene.Add<Light>(entity).type = LightType::Spot;
        scene.GetTransform(entity).rotation = Quat::FromEuler(math::ToRadians(-90.0f), 0.0f, 0.0f);
        break;
    case CreateKind::Sprite:
        scene.Add<SpriteRenderer>(entity);
        // Sprites are placed in pixels of the view, from its bottom-left corner.
        scene.GetTransform(entity).position = {200.0f, 200.0f, 0.0f};
        break;
    }

    const Entity created[] = {entity};
    m_document.Push(std::make_unique<CreateEntitiesCommand>(std::format("Create {}", name),
                                                            CaptureSubtrees(scene, created)));
    m_document.GetSelection().Set(scene.GetId(entity));
    return entity;
}

void Editor::DeleteSelection()
{
    m_inspector->CommitEdit();
    const std::vector<Entity> selected = GetSelectedEntities();
    if (selected.empty())
    {
        return;
    }
    auto command = std::make_unique<DestroyEntitiesCommand>(m_document.GetScene(), selected);
    if (!command->IsEmpty())
    {
        m_document.Execute(std::move(command));
    }
    m_document.GetSelection().Clear();
}

void Editor::DuplicateSelection()
{
    m_inspector->CommitEdit();
    const std::vector<Entity> selected = GetSelectedEntities();
    if (selected.empty())
    {
        return;
    }
    Scene& scene = m_document.GetScene();
    const std::vector<Entity> copies = DuplicateEntities(scene, selected);
    if (copies.empty())
    {
        return;
    }
    const std::string name = copies.size() == 1 ? std::format("Duplicate {}", scene.GetEntityName(copies[0]))
                                                : std::format("Duplicate ({} objects)", copies.size());
    m_document.Push(std::make_unique<CreateEntitiesCommand>(name, CaptureSubtrees(scene, copies)));
    std::vector<EntityId> ids;
    for (const Entity copy : copies)
    {
        ids.push_back(scene.GetId(copy));
    }
    m_document.GetSelection().Set(ids);
}

void Editor::FrameSelection()
{
    m_sceneView->Frame(GetSelectedEntities());
}

void Editor::Undo()
{
    m_inspector->CommitEdit();
    if (!m_sceneView->GetGizmo().IsActive() && m_document.Undo())
    {
        AE_LOG_DEBUG(kLog, "Undo");
    }
}

void Editor::Redo()
{
    m_inspector->CommitEdit();
    if (!m_sceneView->GetGizmo().IsActive())
    {
        m_document.Redo();
    }
}

// Files -----------------------------------------------------------------------------------------------------

bool Editor::OpenScene(const fs::Path& path)
{
    m_inspector->CommitEdit();
    const SceneLoadResult result = m_document.Open(path);
    if (result.success)
    {
        m_sceneView->Frame({});
    }
    return result.success;
}

void Editor::RequestAction(PendingAction action)
{
    m_inspector->CommitEdit();
    if (m_document.IsDirty())
    {
        m_prompting = action;
        m_openPromptPopup = true;
        return;
    }
    RunAction(action);
}

void Editor::RunAction(PendingAction action)
{
    switch (action)
    {
    case PendingAction::NewScene:
        m_document.NewDefault();
        m_sceneView->Frame({});
        break;
    case PendingAction::OpenScene:
        ShowOpenDialog();
        break;
    case PendingAction::OpenScenePath:
        OpenScene(m_pendingPath);
        break;
    case PendingAction::OpenProject:
        if (m_services.openProject && m_services.openProject(m_pendingPath))
        {
            OnProjectOpened();
        }
        break;
    case PendingAction::Quit:
        m_quitConfirmed = true;
        break;
    case PendingAction::None:
        break;
    }
}

bool Editor::RequestQuit()
{
    if (m_quitConfirmed)
    {
        return true;
    }
    RequestAction(PendingAction::Quit);
    return m_quitConfirmed;
}

void Editor::DrawUnsavedChangesPopup()
{
    constexpr const char* kTitle = "Unsaved Changes";
    if (m_openPromptPopup)
    {
        ImGui::OpenPopup(kTitle);
        m_openPromptPopup = false;
    }
    if (!ImGui::BeginPopupModal(kTitle, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }
    ImGui::Text("Save the changes to %s?", m_document.GetDisplayName().c_str());
    ImGui::TextDisabled("Your changes are lost if you don't save them.");
    ImGui::Spacing();
    if (ImGui::Button("Save"))
    {
        const PendingAction then = m_prompting;
        m_prompting = PendingAction::None;
        ImGui::CloseCurrentPopup();
        Save(then);
    }
    ImGui::SameLine();
    if (ImGui::Button("Don't Save"))
    {
        const PendingAction then = m_prompting;
        m_prompting = PendingAction::None;
        ImGui::CloseCurrentPopup();
        RunAction(then);
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        m_prompting = PendingAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Editor::Save(PendingAction then)
{
    m_inspector->CommitEdit();
    if (!m_document.HasPath())
    {
        SaveAs(then);
        return;
    }
    if (m_document.Save())
    {
        RunAction(then);
    }
}

void Editor::SaveAs(PendingAction then)
{
    m_inspector->CommitEdit();
    if (!m_services.platform || m_dialog)
    {
        return;
    }
    fs::Path location = m_document.HasPath() ? m_document.GetPath() : GetSceneFolder() / "Untitled.scene";
    fs::CreateDirectories(location.parent_path());
    m_afterDialog = then;
    FileDialogDesc desc;
    desc.kind = FileDialogKind::Save;
    desc.filters.push_back({"AetherEngine scene", "scene"});
    desc.defaultLocation = location;
    StartDialog(desc, DialogKind::SaveScene);
}

void Editor::ShowOpenDialog()
{
    if (!m_services.platform || m_dialog)
    {
        return;
    }
    m_afterDialog = PendingAction::None;
    FileDialogDesc desc;
    desc.kind = FileDialogKind::Open;
    desc.filters.push_back({"AetherEngine scene", "scene"});
    desc.defaultLocation = m_document.HasPath() ? m_document.GetPath().parent_path() : GetSceneFolder();
    StartDialog(desc, DialogKind::OpenScene);
}

void Editor::ShowOpenProjectDialog()
{
    if (!m_services.platform || m_dialog || !m_services.openProject)
    {
        return;
    }
    m_afterDialog = PendingAction::None;
    FileDialogDesc desc;
    desc.kind = FileDialogKind::Folder;
    if (m_services.assets && m_services.assets->IsOpen())
    {
        desc.defaultLocation = m_services.assets->GetProjectRoot().parent_path();
    }
    StartDialog(desc, DialogKind::OpenProject);
}

void Editor::StartDialog(const FileDialogDesc& dialogDesc, DialogKind kind)
{
    m_dialog = std::make_shared<DialogResult>();
    m_dialogKind = kind;
    FileDialogDesc desc = dialogDesc;
    desc.parent = m_services.window;
    std::shared_ptr<DialogResult> result = m_dialog;
    m_services.platform->ShowFileDialog(desc,
                                        [result](std::optional<fs::Path> path)
                                        {
                                            std::scoped_lock lock(result->mutex);
                                            result->path = std::move(path);
                                            result->done = true;
                                        });
}

void Editor::PollFileDialog()
{
    if (!m_dialog)
    {
        return;
    }
    std::optional<fs::Path> path;
    {
        std::scoped_lock lock(m_dialog->mutex);
        if (!m_dialog->done)
        {
            return;
        }
        path = m_dialog->path;
    }
    m_dialog.reset();
    if (!path)
    {
        m_afterDialog = PendingAction::None;
        return; // cancelled
    }
    switch (m_dialogKind)
    {
    case DialogKind::SaveScene:
    {
        fs::Path target = *path;
        if (!target.has_extension())
        {
            target += ".scene";
        }
        if (m_document.SaveAs(target))
        {
            RunAction(m_afterDialog);
        }
        break;
    }
    case DialogKind::OpenScene:
        OpenScene(*path);
        break;
    case DialogKind::OpenProject:
        RequestOpenProject(*path);
        break;
    }
    m_afterDialog = PendingAction::None;
}

// Projects and assets --------------------------------------------------------------------------------------

fs::Path Editor::GetSceneFolder() const
{
    if (m_services.assets && m_services.assets->IsOpen())
    {
        return m_services.assets->GetAssetsFolder() / "Scenes";
    }
    return m_services.defaultSceneFolder;
}

void Editor::RequestOpenScene(const fs::Path& path)
{
    m_pendingPath = path;
    RequestAction(PendingAction::OpenScenePath);
}

void Editor::RequestOpenProject(const fs::Path& projectRoot)
{
    if (!m_services.openProject)
    {
        return;
    }
    m_pendingPath = projectRoot;
    RequestAction(PendingAction::OpenProject);
}

void Editor::OnProjectOpened()
{
    m_inspector->CommitEdit();
    m_selectedAsset = {};
    m_assetBrowser->OnProjectChanged();
    m_document.NewDefault();
    m_sceneView->Frame({});
}

void Editor::SelectAsset(const AssetGuid& guid)
{
    m_inspector->CommitEdit();
    m_selectedAsset = guid;
    if (guid)
    {
        m_document.GetSelection().Clear();
    }
    m_assetSelectionVersion = m_document.GetSelection().GetVersion();
}

std::string Editor::GetAssetName(const AssetGuid& guid) const
{
    if (!guid)
    {
        return "None";
    }
    if (const std::string_view name = builtin::GetName(guid); !name.empty())
    {
        return std::string(name);
    }
    if (m_services.assets)
    {
        return m_services.assets->GetDisplayName(guid);
    }
    return std::format("Missing ({})", guid.ToString());
}

assets::AssetType Editor::GetAssetType(const AssetGuid& guid) const
{
    if (builtin::IsBuiltin(guid))
    {
        return builtin::GetName(guid).empty() ? assets::AssetType::Unknown : assets::AssetType::Mesh;
    }
    return m_services.assets ? m_services.assets->GetAssetType(guid) : assets::AssetType::Unknown;
}

Entity Editor::InstantiateAsset(const AssetGuid& guid, Entity parent, std::optional<Vec3> position)
{
    m_inspector->CommitEdit();
    Scene& scene = m_document.GetScene();
    if (parent && !scene.IsAlive(parent))
    {
        parent = {};
    }
    const assets::AssetType type = GetAssetType(guid);
    std::string name = GetAssetName(guid);
    // "Ship.gltf" -> "Ship", "Ship.gltf/mesh/Hull" -> "Hull".
    name = std::string(LastPathPart(name));
    if (const usize dot = name.find_last_of('.'); dot != std::string::npos && dot > 0)
    {
        name.resize(dot);
    }
    Entity root;
    if (type == assets::AssetType::Model && m_services.assets)
    {
        const std::optional<std::vector<u8>> data = m_services.assets->LoadArtifact(guid);
        const std::optional<assets::ModelData> model = data ? assets::DecodeModel(*data) : std::nullopt;
        if (!model)
        {
            AE_LOG_WARN(kLog, "Cannot place {}: it is not imported (the Assets panel shows why)", name);
            return {};
        }
        root = InstantiateModel(scene, *model, name, parent);
    }
    else if (type == assets::AssetType::Mesh)
    {
        root = InstantiateMesh(scene, guid, name, parent);
    }
    if (!root)
    {
        return {};
    }
    if (position)
    {
        scene.GetTransform(root).position = *position;
    }
    const Entity created[] = {root};
    m_document.Push(std::make_unique<CreateEntitiesCommand>(
        std::format("Create {}", scene.GetEntityName(root)), CaptureSubtrees(scene, created)));
    m_document.GetSelection().Set(scene.GetId(root));
    m_selectedAsset = {};
    return root;
}

bool Editor::AssignAsset(Entity entity, const AssetGuid& guid)
{
    m_inspector->CommitEdit();
    Scene& scene = m_document.GetScene();
    if (!scene.IsAlive(entity))
    {
        return false;
    }
    const assets::AssetType type = GetAssetType(guid);
    const refl::TypeId meshRendererType = refl::TypeIdOf<MeshRenderer>();
    const refl::TypeId spriteRendererType = refl::TypeIdOf<SpriteRenderer>();
    refl::TypeId changedType;
    if (MeshRenderer* renderer = scene.TryGet<MeshRenderer>(entity);
        renderer && (type == assets::AssetType::Material || type == assets::AssetType::Texture))
    {
        changedType = meshRendererType;
    }
    else if (scene.TryGet<SpriteRenderer>(entity) && type == assets::AssetType::Texture)
    {
        changedType = spriteRendererType;
    }
    else
    {
        return false;
    }
    ComponentChange change{
        scene.GetId(entity), changedType, CaptureComponent(scene, entity, changedType), {}};
    if (changedType == meshRendererType)
    {
        MeshRenderer& renderer = *scene.TryGet<MeshRenderer>(entity);
        if (type == assets::AssetType::Material)
        {
            renderer.material = AssetRef(guid);
        }
        else
        {
            renderer.baseColorTexture = AssetRef(guid);
        }
    }
    else
    {
        scene.TryGet<SpriteRenderer>(entity)->texture = AssetRef(guid);
    }
    change.after = CaptureComponent(scene, entity, changedType);
    std::vector<ComponentChange> changes;
    changes.push_back(std::move(change));
    m_document.Push(std::make_unique<EditComponentsCommand>(std::format("Assign {}", GetAssetName(guid)),
                                                            std::move(changes)));
    return true;
}

} // namespace aether::editor
