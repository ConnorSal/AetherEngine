#include <aether/core/Log.h>

#include "ImGuiRenderer.h"
#include "Panels.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace aether::editor
{
namespace
{

constexpr std::string_view kLog = "Editor";

// Tile colours by asset type (thumbnails for everything without an image).
ImU32 TypeColor(assets::AssetType type)
{
    switch (type)
    {
    case assets::AssetType::Texture:
        return IM_COL32(70, 120, 170, 255);
    case assets::AssetType::Mesh:
        return IM_COL32(80, 150, 110, 255);
    case assets::AssetType::Material:
        return IM_COL32(170, 110, 60, 255);
    case assets::AssetType::Model:
        return IM_COL32(60, 140, 140, 255);
    case assets::AssetType::Font:
        return IM_COL32(140, 90, 160, 255);
    case assets::AssetType::Audio:
        return IM_COL32(170, 80, 110, 255);
    case assets::AssetType::Scene:
        return IM_COL32(110, 110, 170, 255);
    case assets::AssetType::Unknown:
        break;
    }
    return IM_COL32(90, 90, 90, 255);
}

const char* TypeLabel(assets::AssetType type)
{
    switch (type)
    {
    case assets::AssetType::Texture:
        return "TEX";
    case assets::AssetType::Mesh:
        return "MESH";
    case assets::AssetType::Material:
        return "MAT";
    case assets::AssetType::Model:
        return "MODEL";
    case assets::AssetType::Font:
        return "FONT";
    case assets::AssetType::Audio:
        return "AUDIO";
    case assets::AssetType::Scene:
        return "SCENE";
    case assets::AssetType::Unknown:
        break;
    }
    return "?";
}

// The texture that stands for an asset in its thumbnail: a texture itself, a font's atlas, a material's
// base colour texture.
AssetGuid ThumbnailTexture(const assets::AssetDatabase& database, const AssetBrowserItem& item)
{
    if (item.type == assets::AssetType::Texture)
    {
        return item.guid;
    }
    if (item.type == assets::AssetType::Font)
    {
        if (const assets::AssetRecord* record = database.FindRecord(item.file))
        {
            for (const assets::SubAsset& sub : record->assets)
            {
                if (sub.type == assets::AssetType::Texture)
                {
                    return sub.guid;
                }
            }
        }
    }
    if (item.type == assets::AssetType::Material)
    {
        if (const std::optional<std::vector<u8>> data = database.LoadArtifact(item.guid))
        {
            if (const std::optional<assets::MaterialData> material = assets::DecodeMaterial(*data))
            {
                return material->baseColorTexture;
            }
        }
    }
    return {};
}

std::string FitText(std::string_view text, f32 width)
{
    std::string fitted(text);
    if (ImGui::CalcTextSize(fitted.c_str()).x <= width)
    {
        return fitted;
    }
    while (!fitted.empty() && ImGui::CalcTextSize((fitted + "...").c_str()).x > width)
    {
        fitted.pop_back();
    }
    return fitted + "...";
}

} // namespace

void AssetBrowserPanel::OnProjectChanged()
{
    m_folder.clear();
    m_search.clear();
    m_expanded.clear();
    m_renaming = {};
}

void AssetBrowserPanel::Draw()
{
    if (!ImGui::Begin(kAssetsWindow))
    {
        ImGui::End();
        return;
    }
    assets::AssetDatabase* database = m_editor.GetAssets();
    if (!database || !database->IsOpen())
    {
        ImGui::TextDisabled("No project is open. File > Open Project... picks a project folder.");
        ImGui::End();
        return;
    }
    if (m_hasFolderRequest)
    {
        m_folder = m_openFolderRequest;
        m_hasFolderRequest = false;
    }

    const f32 treeWidth = 200.0f * ImGui::GetStyle().FontScaleDpi;
    if (ImGui::BeginChild("folders", ImVec2(treeWidth, 0.0f),
                          ImGuiChildFlags_ResizeX | ImGuiChildFlags_Borders))
    {
        DrawFolderTree(*database);
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginGroup();
    DrawToolbar(*database);
    if (ImGui::BeginChild("tiles", ImVec2(0.0f, 0.0f)))
    {
        DrawTiles(*database);
    }
    ImGui::EndChild();
    ImGui::EndGroup();
    DrawRenamePopup(*database);
    DrawNewFolderPopup(*database);
    ImGui::End();
}

void AssetBrowserPanel::DrawFolderTree(assets::AssetDatabase& database)
{
    const std::vector<std::string> folders = database.GetFolders();
    DrawFolderNode(database, "", "Assets", folders);
}

void AssetBrowserPanel::DrawFolderNode(assets::AssetDatabase& database, const std::string& path,
                                       std::string_view name, const std::vector<std::string>& folders)
{
    std::vector<const std::string*> children;
    for (const std::string& folder : folders)
    {
        if (ParentFolder(folder) == path && folder != path)
        {
            children.push_back(&folder);
        }
    }
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth;
    if (children.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (path.empty())
    {
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    }
    if (path == m_folder && m_search.empty())
    {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    // Keep the shown folder's parents open.
    if (!m_folder.empty() && (m_folder.starts_with(path + "/") || path.empty()))
    {
        ImGui::SetNextItemOpen(true, ImGuiCond_Appearing);
    }
    ImGui::PushID(path.c_str());
    const bool open =
        ImGui::TreeNodeEx("##folder", flags, "%.*s", static_cast<int>(name.size()), name.data());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
    {
        m_folder = path;
        m_search.clear();
    }
    AcceptMoveInto(database, path);
    if (open)
    {
        for (const std::string* child : children)
        {
            DrawFolderNode(database, *child, LastPathPart(*child), folders);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void AssetBrowserPanel::DrawToolbar(assets::AssetDatabase& database)
{
    // Breadcrumbs: Assets > Models > Ships
    if (ImGui::SmallButton("Assets"))
    {
        m_folder.clear();
        m_search.clear();
    }
    AcceptMoveInto(database, "");
    usize start = 0;
    while (start < m_folder.size())
    {
        const usize slash = m_folder.find('/', start);
        const usize end = slash == std::string::npos ? m_folder.size() : slash;
        const std::string part = m_folder.substr(start, end - start);
        const std::string upTo = m_folder.substr(0, end);
        ImGui::SameLine(0.0f, 2.0f);
        ImGui::TextDisabled(">");
        ImGui::SameLine(0.0f, 2.0f);
        ImGui::PushID(upTo.c_str());
        if (ImGui::SmallButton(part.c_str()))
        {
            m_openFolderRequest = upTo;
            m_hasFolderRequest = true;
            m_search.clear();
        }
        AcceptMoveInto(database, upTo);
        ImGui::PopID();
        start = end + 1;
    }

    ImGui::SameLine();
    const f32 scale = ImGui::GetStyle().FontScaleDpi;
    const f32 right = ImGui::GetContentRegionAvail().x;
    const f32 searchWidth = std::min(220.0f * scale, right * 0.4f);
    const f32 sliderWidth = 90.0f * scale;
    ImGui::SameLine(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + right - searchWidth -
                                                         sliderWidth -
                                                         ImGui::GetStyle().ItemSpacing.x * 2.0f));
    ImGui::SetNextItemWidth(searchWidth);
    char buffer[256];
    const usize length = std::min(m_search.size(), sizeof(buffer) - 1);
    std::copy_n(m_search.data(), length, buffer);
    buffer[length] = '\0';
    if (ImGui::InputTextWithHint("##search", "Search this folder and below", buffer, sizeof(buffer)))
    {
        m_search = buffer;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(sliderWidth);
    ImGui::SliderFloat("##size", &m_tileSize, 56.0f, 160.0f, "Size %.0f");
    ImGui::Separator();
}

void AssetBrowserPanel::DrawTiles(assets::AssetDatabase& database)
{
    const std::vector<AssetBrowserItem> items = ListAssets(database, m_folder, m_search);
    const f32 scale = ImGui::GetStyle().FontScaleDpi;
    const f32 tile = m_tileSize * scale;
    const f32 spacing = ImGui::GetStyle().ItemSpacing.x;
    const f32 width = ImGui::GetContentRegionAvail().x;
    const int columns = std::max(1, static_cast<int>((width + spacing) / (tile + spacing)));

    int column = 0;
    const auto place = [&](const AssetBrowserItem& item)
    {
        if (column > 0)
        {
            ImGui::SameLine();
        }
        DrawTile(database, item);
        column = (column + 1) % columns;
    };
    for (const AssetBrowserItem& item : items)
    {
        place(item);
        if (item.kind == AssetBrowserItem::Kind::File && item.hasSubAssets && m_expanded[item.guid])
        {
            for (const AssetBrowserItem& sub : ListSubAssets(database, item.file))
            {
                place(sub);
            }
        }
    }
    if (items.empty())
    {
        ImGui::TextDisabled(m_search.empty() ? "This folder is empty. Copy files into %s"
                                             : "Nothing matches the search.",
                            database.GetAbsolutePath(m_folder).string().c_str());
    }

    // Background: deselect, and the folder menu.
    if (ImGui::IsWindowHovered() && !ImGui::IsAnyItemHovered() &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        m_editor.SelectAsset({});
    }
    if (ImGui::BeginPopupContextWindow("folderMenu",
                                       ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
    {
        if (ImGui::MenuItem("New Folder..."))
        {
            m_newFolderBuffer = "New Folder";
            m_openNewFolder = true;
        }
        if (ImGui::MenuItem("Show in Explorer"))
        {
            ShowInExplorer(database.GetAbsolutePath(m_folder));
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Refresh"))
        {
            database.Refresh();
        }
        if (ImGui::MenuItem("Reimport All"))
        {
            database.ReimportAll();
        }
        ImGui::EndPopup();
    }
}

void AssetBrowserPanel::DrawTile(assets::AssetDatabase& database, const AssetBrowserItem& item)
{
    const f32 scale = ImGui::GetStyle().FontScaleDpi;
    const f32 tile = m_tileSize * scale;
    const f32 lineHeight = ImGui::GetTextLineHeight();
    const ImVec2 size(tile, tile + lineHeight + 4.0f);
    const std::string id =
        item.kind == AssetBrowserItem::Kind::Folder ? "folder:" + item.path : "asset:" + item.guid.ToString();
    ImGui::PushID(id.c_str());

    const ImVec2 min = ImGui::GetCursorScreenPos();
    const bool selected =
        item.kind != AssetBrowserItem::Kind::Folder && item.guid == m_editor.GetSelectedAsset();
    ImGui::SetNextItemAllowOverlap(); // the expand arrow sits on top
    if (ImGui::InvisibleButton("##tile", size))
    {
        if (item.kind == AssetBrowserItem::Kind::Folder)
        {
            m_editor.SelectAsset({});
        }
        else
        {
            m_editor.SelectAsset(item.guid);
        }
    }
    const bool hovered = ImGui::IsItemHovered();
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        if (item.kind == AssetBrowserItem::Kind::Folder)
        {
            m_openFolderRequest = item.path;
            m_hasFolderRequest = true;
            m_search.clear();
        }
        else if (item.type == assets::AssetType::Scene)
        {
            m_editor.RequestOpenScene(database.GetAbsolutePath(item.path));
        }
        else if (item.hasSubAssets)
        {
            m_expanded[item.guid] = !m_expanded[item.guid];
        }
    }
    if (item.kind != AssetBrowserItem::Kind::Folder &&
        ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
    {
        ImGui::SetDragDropPayload(kAssetPayload, &item.guid, sizeof(AssetGuid));
        ImGui::Text("%s", m_editor.GetAssetName(item.guid).c_str());
        ImGui::TextDisabled("%s",
                            item.type == assets::AssetType::Model || item.type == assets::AssetType::Mesh
                                ? "Drop into the Scene view or the Hierarchy"
                                : "Drop onto an object or a field");
        ImGui::EndDragDropSource();
    }
    if (item.kind == AssetBrowserItem::Kind::Folder)
    {
        AcceptMoveInto(database, item.path);
    }
    if (hovered && item.kind != AssetBrowserItem::Kind::Folder)
    {
        std::string tip = m_editor.GetAssetName(item.guid);
        if (const assets::AssetRecord* record = database.FindRecord(item.file))
        {
            if (record->status == assets::ImportStatus::Failed)
            {
                tip += "\nImport failed: " + record->error;
            }
            else if (record->status == assets::ImportStatus::Pending)
            {
                tip += "\nImporting...";
            }
            else if (!record->warnings.empty())
            {
                tip += std::format("\n{} warning(s): {}", record->warnings.size(), record->warnings.front());
            }
        }
        ImGui::SetItemTooltip("%s", tip.c_str());
    }
    DrawTileMenu(database, item);

    ImDrawList& drawList = *ImGui::GetWindowDrawList();
    const ImVec2 max(min.x + size.x, min.y + size.y);
    if (selected || hovered)
    {
        drawList.AddRectFilled(min, max, selected ? IM_COL32(60, 90, 140, 200) : IM_COL32(255, 255, 255, 24),
                               4.0f);
    }
    const f32 pad = 6.0f * scale;
    const ImVec2 thumbMin(min.x + pad, min.y + pad);
    const ImVec2 thumbMax(min.x + tile - pad, min.y + tile - pad);
    DrawThumbnail(item, thumbMin, thumbMax, drawList);

    // Status marks: failed imports in red, pending ones with dots.
    if (item.status == assets::ImportStatus::Failed)
    {
        drawList.AddRect(thumbMin, thumbMax, IM_COL32(220, 60, 60, 255), 3.0f, 0, 2.0f);
        drawList.AddText(ImVec2(thumbMin.x + 3.0f, thumbMin.y + 2.0f), IM_COL32(255, 90, 90, 255), "!");
    }
    else if (item.status == assets::ImportStatus::Pending)
    {
        drawList.AddText(ImVec2(thumbMin.x + 3.0f, thumbMin.y + 2.0f), IM_COL32(255, 255, 255, 220), "...");
    }
    if (item.kind == AssetBrowserItem::Kind::File && item.hasSubAssets)
    {
        const bool expanded = m_expanded[item.guid];
        const ImVec2 arrow(thumbMax.x - lineHeight,
                           thumbMin.y + (thumbMax.y - thumbMin.y) * 0.5f - lineHeight * 0.5f);
        ImGui::SetCursorScreenPos(arrow);
        if (ImGui::ArrowButton("##expand", expanded ? ImGuiDir_Left : ImGuiDir_Right))
        {
            m_expanded[item.guid] = !expanded;
        }
        ImGui::SetItemTooltip(expanded ? "Hide the meshes and materials inside"
                                       : "Show the meshes and materials inside");
    }

    const std::string label = FitText(item.name, tile - 4.0f);
    const f32 labelWidth = ImGui::CalcTextSize(label.c_str()).x;
    const ImU32 textColor = item.kind == AssetBrowserItem::Kind::SubAsset ? IM_COL32(190, 200, 215, 255)
                                                                          : IM_COL32(230, 230, 230, 255);
    drawList.AddText(ImVec2(min.x + (tile - labelWidth) * 0.5f, min.y + tile), textColor, label.c_str());

    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy(size);
    ImGui::PopID();
}

void AssetBrowserPanel::DrawThumbnail(const AssetBrowserItem& item, ImVec2 min, ImVec2 max,
                                      ImDrawList& drawList)
{
    if (item.kind == AssetBrowserItem::Kind::Folder)
    {
        const f32 w = max.x - min.x;
        const f32 h = max.y - min.y;
        const ImVec2 tabMax(min.x + w * 0.45f, min.y + h * 0.3f);
        drawList.AddRectFilled(ImVec2(min.x, min.y + h * 0.18f), tabMax, IM_COL32(200, 160, 70, 255), 3.0f);
        drawList.AddRectFilled(ImVec2(min.x, min.y + h * 0.28f), ImVec2(max.x, max.y - h * 0.08f),
                               IM_COL32(225, 185, 85, 255), 3.0f);
        return;
    }
    assets::AssetDatabase* database = m_editor.GetAssets();
    SceneRenderer* sceneRenderer = m_editor.m_services.sceneRenderer;
    render::Renderer* renderer = m_editor.m_services.renderer;
    if (database && sceneRenderer && renderer && item.status != assets::ImportStatus::Pending)
    {
        if (const AssetGuid textureGuid = ThumbnailTexture(*database, item))
        {
            if (const rhi::TextureHandle texture = sceneRenderer->FindTexture(AssetRef(textureGuid)))
            {
                const rhi::BindlessIndex index = renderer->GetDevice().GetBindlessIndex(texture);
                // Keep the aspect ratio inside the square.
                ImVec2 a = min;
                ImVec2 b = max;
                if (const rhi::TextureDesc* desc = renderer->GetDevice().GetTextureDesc(texture))
                {
                    const f32 aspect =
                        static_cast<f32>(desc->width) / static_cast<f32>(std::max(desc->height, 1u));
                    const f32 w = b.x - a.x;
                    const f32 h = b.y - a.y;
                    if (aspect > 1.0f)
                    {
                        const f32 shrink = (h - h / aspect) * 0.5f;
                        a.y += shrink;
                        b.y -= shrink;
                    }
                    else if (aspect < 1.0f)
                    {
                        const f32 shrink = (w - w * aspect) * 0.5f;
                        a.x += shrink;
                        b.x -= shrink;
                    }
                }
                drawList.AddRectFilled(min, max, IM_COL32(30, 30, 34, 255), 3.0f);
                drawList.AddImage(ImTextureRef(ImGuiRenderer::ToTextureId(index)), a, b);
                if (item.type == assets::AssetType::Material)
                {
                    drawList.AddRect(min, max, TypeColor(item.type), 3.0f, 0, 2.0f);
                }
                return;
            }
        }
    }
    drawList.AddRectFilled(min, max, TypeColor(item.type), 4.0f);
    const char* label = TypeLabel(item.type);
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    drawList.AddText(ImVec2((min.x + max.x - textSize.x) * 0.5f, (min.y + max.y - textSize.y) * 0.5f),
                     IM_COL32(255, 255, 255, 230), label);
}

void AssetBrowserPanel::DrawTileMenu(assets::AssetDatabase& database, const AssetBrowserItem& item)
{
    if (!ImGui::BeginPopupContextItem("tileMenu"))
    {
        return;
    }
    if (item.kind == AssetBrowserItem::Kind::Folder)
    {
        if (ImGui::MenuItem("Open"))
        {
            m_openFolderRequest = item.path;
            m_hasFolderRequest = true;
        }
        if (ImGui::MenuItem("Show in Explorer"))
        {
            ShowInExplorer(database.GetAbsolutePath(item.path));
        }
        ImGui::EndPopup();
        return;
    }
    if (item.type == assets::AssetType::Model || item.type == assets::AssetType::Mesh)
    {
        if (ImGui::MenuItem("Place in Scene"))
        {
            m_editor.InstantiateAsset(item.guid, {}, m_editor.m_sceneView->GetCamera().GetPivot());
        }
    }
    if (item.type == assets::AssetType::Scene && ImGui::MenuItem("Open Scene"))
    {
        m_editor.RequestOpenScene(database.GetAbsolutePath(item.path));
    }
    if (ImGui::MenuItem("Reimport"))
    {
        database.Reimport(item.file);
    }
    if (item.kind == AssetBrowserItem::Kind::File && ImGui::MenuItem("Rename..."))
    {
        m_renaming = item.file;
        m_renameBuffer = std::string(LastPathPart(item.path));
        m_openRename = true;
    }
    if (ImGui::MenuItem("Show in Explorer"))
    {
        ShowInExplorer(database.GetAbsolutePath(ParentFolder(item.path)));
    }
    if (ImGui::MenuItem("Copy GUID"))
    {
        ImGui::SetClipboardText(item.guid.ToString().c_str());
    }
    ImGui::EndPopup();
}

void AssetBrowserPanel::DrawRenamePopup(assets::AssetDatabase& database)
{
    constexpr const char* kTitle = "Rename Asset";
    if (m_openRename)
    {
        ImGui::OpenPopup(kTitle);
        m_openRename = false;
    }
    if (!ImGui::BeginPopupModal(kTitle, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }
    const assets::AssetRecord* record = database.FindRecord(m_renaming);
    if (!record)
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextDisabled("The .meta file moves with it, so scenes keep their references.");
    char buffer[256];
    const usize length = std::min(m_renameBuffer.size(), sizeof(buffer) - 1);
    std::copy_n(m_renameBuffer.data(), length, buffer);
    buffer[length] = '\0';
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(320.0f * ImGui::GetStyle().FontScaleDpi);
    const bool enter =
        ImGui::InputText("##name", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);
    m_renameBuffer = buffer;
    if (ImGui::Button("Rename") || enter)
    {
        const std::string_view folder = ParentFolder(record->path);
        const std::string target =
            folder.empty() ? m_renameBuffer : std::format("{}/{}", folder, m_renameBuffer);
        if (target != record->path && !m_renameBuffer.empty() && !database.Move(m_renaming, target))
        {
            AE_LOG_WARN(kLog, "Could not rename '{}' to '{}' (is the name taken?)", record->path, target);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void AssetBrowserPanel::DrawNewFolderPopup(assets::AssetDatabase& database)
{
    constexpr const char* kTitle = "New Folder";
    if (m_openNewFolder)
    {
        ImGui::OpenPopup(kTitle);
        m_openNewFolder = false;
    }
    if (!ImGui::BeginPopupModal(kTitle, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        return;
    }
    char buffer[256];
    const usize length = std::min(m_newFolderBuffer.size(), sizeof(buffer) - 1);
    std::copy_n(m_newFolderBuffer.data(), length, buffer);
    buffer[length] = '\0';
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(320.0f * ImGui::GetStyle().FontScaleDpi);
    const bool enter =
        ImGui::InputText("##name", buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue);
    m_newFolderBuffer = buffer;
    if (ImGui::Button("Create") || enter)
    {
        const std::string path =
            m_folder.empty() ? m_newFolderBuffer : std::format("{}/{}", m_folder, m_newFolderBuffer);
        if (!m_newFolderBuffer.empty() && !database.CreateFolder(path))
        {
            AE_LOG_WARN(kLog, "Could not create the folder '{}'", path);
        }
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void AssetBrowserPanel::AcceptMoveInto(assets::AssetDatabase& database, const std::string& folder)
{
    if (!ImGui::BeginDragDropTarget())
    {
        return;
    }
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
    {
        AssetGuid guid;
        std::memcpy(&guid, payload->Data, sizeof(AssetGuid));
        // Sub-assets move with their file.
        const std::optional<assets::AssetInfo> info = database.Find(guid);
        if (info && info->file)
        {
            const std::string_view name = info->file->GetFileName();
            const std::string target =
                folder.empty() ? std::string(name) : std::format("{}/{}", folder, name);
            if (target != info->file->path && !database.Move(info->file->guid, target))
            {
                AE_LOG_WARN(kLog, "Could not move '{}' to '{}'", info->file->path, target);
            }
        }
    }
    ImGui::EndDragDropTarget();
}

void AssetBrowserPanel::ShowInExplorer(const fs::Path& path)
{
    if (m_editor.m_services.platform)
    {
        m_editor.m_services.platform->OpenPath(path);
    }
}

} // namespace aether::editor
