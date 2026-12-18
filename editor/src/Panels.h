#pragma once

#include <aether/assets/ImportSettings.h>
#include <aether/reflection/TypeInfo.h>

#include "Editor.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace aether::editor
{

inline constexpr const char* kHierarchyWindow = "Hierarchy";
inline constexpr const char* kInspectorWindow = "Inspector";
inline constexpr const char* kSceneWindow = "Scene";
inline constexpr const char* kConsoleWindow = "Console";
inline constexpr const char* kAssetsWindow = "Assets";

// Drag and drop payload for game objects dragged out of the Hierarchy: the dragged objects are the selection.
inline constexpr const char* kEntityPayload = "AE_ENTITIES";

// The game objects as a tree: select, rename, drag to re-parent or reorder, create and delete.
class HierarchyPanel
{
public:
    explicit HierarchyPanel(Editor& editor)
        : m_editor(editor)
    {
    }
    void Draw();

private:
    enum class DropZone : u8
    {
        Before,
        Inside,
        After,
    };

    void DrawEntity(Entity entity);
    void DrawRenameField(Entity entity);
    void HandleClick(Entity entity);
    void DrawContextMenu(Entity entity);
    void HandleDrop(Entity target, DropZone zone);

    Editor& m_editor;
    std::vector<EntityId> m_visibleOrder; // this frame's rows, for Shift-click ranges
    std::vector<EntityId> m_lastVisibleOrder;
    EntityId m_rangeAnchor;
    EntityId m_pendingSingleSelect; // a click on an already selected row selects only it on release
    std::string m_renameBuffer;
    ImGuiTextFilter m_filter;
    EntityId m_scrollTo;
};

// The selected objects' components, with fields drawn from reflection.
class InspectorPanel
{
public:
    explicit InspectorPanel(Editor& editor)
        : m_editor(editor)
    {
    }
    ~InspectorPanel();
    void Draw();
    // Records the edit in progress (if any) as one undo step.
    void CommitEdit();
    // Script types are about to change layout (hot reload): finish the edit and drop copies of component
    // data.
    void OnTypesChanging();

private:
    struct FieldContext;

    void DrawSceneSettings();
    void DrawAsset(const AssetGuid& guid);
    void DrawAssetPreview(const AssetGuid& guid, assets::AssetType type);
    bool DrawAssetField(const char* id, const refl::FieldInfo* field, AssetRef& asset);
    void DrawName(std::span<const Entity> entities);
    void DrawComponent(const refl::TypeInfo& type, std::span<const Entity> entities);
    bool DrawFields(std::span<const refl::FieldInfo> fields, void* object, FieldContext& context,
                    const std::string& path);
    bool DrawValue(const char* id, const refl::ValueType& type, const refl::FieldInfo* field, void* value,
                   FieldContext& context, const std::string& path);
    void DrawAddComponent(std::span<const Entity> entities);
    void BeginEdit(const refl::TypeInfo& type, std::span<const Entity> entities);
    void BeginSettingsEdit();

    Editor& m_editor;

    // The edit in progress: values before the first change, recorded when no widget is active any more.
    bool m_editing = false;
    bool m_editingSettings = false;
    std::string m_editName;
    refl::TypeId m_editType;
    std::vector<ComponentChange> m_editChanges;
    refl::DataNode m_settingsBefore;
    u64 m_editSelectionVersion = 0;

    // Euler angles shown for rotations, kept while they still describe the stored rotation, so typed values
    // don't jump between equivalent angles.
    struct EulerCache
    {
        Quat rotation;
        Vec3 degrees;
    };
    std::unordered_map<std::string, EulerCache> m_eulerCache;

    // Scratch copy of the component being drawn (widgets edit it, changes are copied to every selected
    // object).
    std::vector<std::byte> m_scratch;
    const refl::TypeInfo* m_scratchType = nullptr;
    void* m_scratchObject = nullptr;
    void ReleaseScratch();

    std::string m_nameBuffer;
    EntityId m_nameBufferFor;

    // Import settings of the selected asset file, edited here until Apply.
    AssetGuid m_settingsFor;
    u64 m_settingsVersion = ~u64(0);
    assets::ReflectedObject m_settings;
    std::string m_settingsSaved; // the settings as last read, to tell when they were changed
    std::string m_assetSearch;   // in asset field pickers
};

// The 3D view: the editor camera, picking, gizmos, grid and icons.
class SceneViewPanel
{
public:
    explicit SceneViewPanel(Editor& editor);
    ~SceneViewPanel();
    void Draw();
    void Submit();
    void Frame(std::span<const Entity> entities);
    Gizmo& GetGizmo() { return m_gizmo; }
    EditorCamera& GetCamera() { return m_camera; }
    bool IsNavigating() const { return m_navigating; }

private:
    void DrawToolbar();
    void UpdateRenderTarget(u32 width, u32 height);
    void HandleCamera(const SceneView& view, bool hovered);
    void HandleGizmoAndPicking(const SceneView& view, bool hovered);
    void DrawOverlays(const SceneView& view, ImDrawList& drawList);
    void DrawGrid(const SceneView& view, ImDrawList& drawList);

    Editor& m_editor;
    EditorCamera m_camera;
    Gizmo m_gizmo;
    rhi::TextureHandle m_target;
    u32 m_targetWidth = 0;
    u32 m_targetHeight = 0;
    bool m_visible = false;
    f32 m_aspect = 1.0f;

    bool m_navigating = false; // right mouse look/fly
    bool m_panning = false;
    bool m_orbiting = false;
    bool m_clickPending = false; // left press on the view that may become a pick
    Vec2 m_clickStart;
    std::vector<TransformStart> m_dragStarts;
    std::vector<ComponentChange> m_dragChanges;
    GizmoDrawList m_gizmoDraw;
};

// The log: messages from every part of the engine, filterable by level and text.
class ConsolePanel
{
public:
    explicit ConsolePanel(Editor& editor)
        : m_editor(editor)
    {
    }
    void Draw();

private:
    Editor& m_editor;
    std::vector<RingBufferLogSink::Entry> m_entries;
    u64 m_seenChanges = ~u64(0);
    bool m_showInfo = true;
    bool m_showWarnings = true;
    bool m_showErrors = true;
    bool m_autoScroll = true;
    ImGuiTextFilter m_filter;
};

// The project's assets: a folder tree and tiles with thumbnails. Drag tiles into the Scene view, the
// Hierarchy or onto asset fields; select one to see its import settings in the Inspector.
class AssetBrowserPanel
{
public:
    explicit AssetBrowserPanel(Editor& editor)
        : m_editor(editor)
    {
    }
    void Draw();
    void OnProjectChanged();

private:
    void DrawFolderTree(assets::AssetDatabase& database);
    void DrawFolderNode(assets::AssetDatabase& database, const std::string& path, std::string_view name,
                        const std::vector<std::string>& folders);
    void DrawToolbar(assets::AssetDatabase& database);
    void DrawTiles(assets::AssetDatabase& database);
    void DrawTile(assets::AssetDatabase& database, const AssetBrowserItem& item);
    void DrawTileMenu(assets::AssetDatabase& database, const AssetBrowserItem& item);
    void DrawThumbnail(const AssetBrowserItem& item, ImVec2 min, ImVec2 max, ImDrawList& drawList);
    void DrawRenamePopup(assets::AssetDatabase& database);
    void DrawNewFolderPopup(assets::AssetDatabase& database);
    void AcceptMoveInto(assets::AssetDatabase& database, const std::string& folder);
    void ShowInExplorer(const fs::Path& path);

    Editor& m_editor;
    std::string m_folder; // shown folder, relative to Assets/ ("" = Assets)
    std::string m_search;
    f32 m_tileSize = 88.0f;
    std::unordered_map<AssetGuid, bool> m_expanded; // files showing their sub-assets
    std::string m_openFolderRequest;
    bool m_hasFolderRequest = false;

    AssetGuid m_renaming;
    std::string m_renameBuffer;
    bool m_openRename = false;
    std::string m_newFolderBuffer;
    bool m_openNewFolder = false;
};

// "fieldOfView" -> "Field Of View".
std::string PrettyName(std::string_view name);

} // namespace aether::editor
