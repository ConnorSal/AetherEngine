#include "Panels.h"

#include <cstring>
#include <imgui_internal.h>

#include <algorithm>

namespace aether::editor
{
namespace
{

// InputText for a std::string, growing the string as the user types.
int ResizeCallback(ImGuiInputTextCallbackData* data)
{
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize)
    {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(static_cast<usize>(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}

bool InputString(const char* label, std::string& text, ImGuiInputTextFlags flags = 0)
{
    flags |= ImGuiInputTextFlags_CallbackResize;
    return ImGui::InputText(label, text.data(), text.capacity() + 1, flags, ResizeCallback, &text);
}

void CreateMenuItems(Editor& editor, Entity parent)
{
    const auto item = [&](const char* label, Editor::CreateKind kind)
    {
        if (ImGui::MenuItem(label))
        {
            editor.CreateObject(kind, parent);
        }
    };
    item(parent ? "Create Empty Child" : "Create Empty", Editor::CreateKind::Empty);
    if (ImGui::BeginMenu("3D Object"))
    {
        item("Cube", Editor::CreateKind::Cube);
        item("Sphere", Editor::CreateKind::Sphere);
        item("Plane", Editor::CreateKind::Plane);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Light"))
    {
        item("Directional Light", Editor::CreateKind::DirectionalLight);
        item("Point Light", Editor::CreateKind::PointLight);
        item("Spot Light", Editor::CreateKind::SpotLight);
        ImGui::EndMenu();
    }
    item("Camera", Editor::CreateKind::Camera);
    item("2D Sprite", Editor::CreateKind::Sprite);
}

} // namespace

void HierarchyPanel::Draw()
{
    m_lastVisibleOrder.swap(m_visibleOrder);
    m_visibleOrder.clear();
    if (!ImGui::Begin(kHierarchyWindow))
    {
        ImGui::End();
        return;
    }
    Scene& scene = m_editor.GetScene();

    if (ImGui::Button("+"))
    {
        ImGui::OpenPopup("CreatePopup");
    }
    ImGui::SetItemTooltip("Create a game object");
    if (ImGui::BeginPopup("CreatePopup"))
    {
        CreateMenuItems(m_editor, {});
        ImGui::EndPopup();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-FLT_MIN);
    // ImGuiTextFilter::Draw() shows its own hint, so pick ours with DrawWithHint().
    m_filter.DrawWithHint("##filter", "Search");
    ImGui::Separator();

    ImGui::BeginChild("Tree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    ImGui::TextDisabled("%s", scene.GetName().c_str());

    if (m_filter.IsActive())
    {
        // A flat list of matching objects.
        scene.ForEachEntity(
            [&](Entity entity)
            {
                const std::string& name = scene.GetEntityName(entity);
                if (m_filter.PassFilter(name.c_str()))
                {
                    const EntityId id = scene.GetId(entity);
                    m_visibleOrder.push_back(id);
                    ImGui::PushID(static_cast<int>(id.value ^ (id.value >> 32)));
                    if (ImGui::Selectable(name.c_str(), m_editor.GetDocument().GetSelection().Contains(id)))
                    {
                        HandleClick(entity);
                    }
                    ImGui::PopID();
                }
            });
    }
    else
    {
        scene.ForEachRoot([&](Entity root) { DrawEntity(root); });
    }

    // The rest of the panel: a drop target for "move to the root", a click target for "select nothing" and a
    // context menu for creating objects.
    const ImVec2 rest = ImGui::GetContentRegionAvail();
    ImGui::InvisibleButton("##empty", ImVec2(std::max(rest.x, 1.0f), std::max(rest.y, 40.0f)));
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyCtrl && !ImGui::GetIO().KeyShift)
    {
        m_editor.GetDocument().GetSelection().Clear();
    }
    if (ImGui::BeginDragDropTarget())
    {
        if (ImGui::AcceptDragDropPayload(kEntityPayload))
        {
            const std::vector<Entity> dragged = m_editor.GetSelectedEntities();
            auto command = std::make_unique<ReparentCommand>(scene, dragged, Entity{});
            if (!command->IsEmpty())
            {
                m_editor.GetDocument().Execute(std::move(command));
            }
        }
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
        {
            AssetGuid guid;
            std::memcpy(&guid, payload->Data, sizeof(AssetGuid));
            m_editor.InstantiateAsset(guid);
        }
        ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopupContextItem("EmptyContext"))
    {
        CreateMenuItems(m_editor, {});
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::End();
}

void HierarchyPanel::DrawEntity(Entity entity)
{
    Scene& scene = m_editor.GetScene();
    Selection& selection = m_editor.GetDocument().GetSelection();
    const EntityId id = scene.GetId(entity);
    m_visibleOrder.push_back(id);

    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding |
                               ImGuiTreeNodeFlags_DrawLinesToNodes;
    if (scene.GetChildCount(entity) == 0)
    {
        flags |= ImGuiTreeNodeFlags_Leaf;
    }
    if (selection.Contains(id))
    {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    // Open the parents of objects selected elsewhere (Scene view clicks), so the selection is visible.
    const EntityId primary = selection.GetPrimary();
    if (primary && primary != id)
    {
        const Entity primaryEntity = scene.FindById(primary);
        if (primaryEntity && scene.IsDescendantOf(primaryEntity, entity) && m_scrollTo != primary)
        {
            ImGui::SetNextItemOpen(true);
        }
    }

    const bool renaming = m_editor.m_renaming == id;
    const void* treeId = reinterpret_cast<const void*>(static_cast<uintptr_t>(id.value));
    const bool open =
        ImGui::TreeNodeEx(treeId, flags, "%s", renaming ? "" : scene.GetEntityName(entity).c_str());

    if (primary == id && m_scrollTo != primary)
    {
        ImGui::SetScrollHereY(0.5f);
        m_scrollTo = primary;
    }

    // Selection: plain click selects, Ctrl toggles, Shift selects a range.
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
    {
        HandleClick(entity);
    }
    if (m_pendingSingleSelect == id && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        if (ImGui::IsItemHovered() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
        {
            selection.Set(id);
        }
        m_pendingSingleSelect = {};
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsItemToggledOpen())
    {
        m_editor.FrameSelection();
    }

    DrawContextMenu(entity);

    // Drag source: drags the selection (selecting the row first if it wasn't selected).
    if (ImGui::BeginDragDropSource())
    {
        if (!selection.Contains(id))
        {
            selection.Set(id);
        }
        const u8 marker = 1;
        ImGui::SetDragDropPayload(kEntityPayload, &marker, sizeof(marker));
        if (selection.Size() == 1)
        {
            ImGui::TextUnformatted(scene.GetEntityName(entity).c_str());
        }
        else
        {
            ImGui::Text("%u objects", static_cast<unsigned>(selection.Size()));
        }
        ImGui::EndDragDropSource();
    }

    // Drop target: the top quarter of the row drops before it, the bottom quarter after it, the middle into
    // it.
    if (ImGui::BeginDragDropTarget())
    {
        const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        const f32 y = ImGui::GetMousePos().y;
        const f32 height = rect.GetHeight();
        DropZone zone = DropZone::Inside;
        if (y < rect.Min.y + height * 0.25f)
        {
            zone = DropZone::Before;
        }
        else if (y > rect.Max.y - height * 0.25f && !open)
        {
            zone = DropZone::After;
        }
        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload(kEntityPayload, ImGuiDragDropFlags_AcceptBeforeDelivery |
                                                                 ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
        {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const ImU32 color = ImGui::GetColorU32(ImGuiCol_DragDropTarget);
            if (zone == DropZone::Inside)
            {
                drawList->AddRect(rect.Min, rect.Max, color, 2.0f, 2.0f);
            }
            else
            {
                const f32 lineY = zone == DropZone::Before ? rect.Min.y : rect.Max.y;
                drawList->AddLine(ImVec2(rect.Min.x, lineY), ImVec2(rect.Max.x, lineY), color, 2.0f);
            }
            if (payload->IsDelivery())
            {
                HandleDrop(entity, zone);
            }
        }
        // An asset: models and meshes become children, materials and textures go onto the object.
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
        {
            AssetGuid guid;
            std::memcpy(&guid, payload->Data, sizeof(AssetGuid));
            const assets::AssetType type = m_editor.GetAssetType(guid);
            if (type == assets::AssetType::Model || type == assets::AssetType::Mesh)
            {
                m_editor.InstantiateAsset(guid, entity);
            }
            else
            {
                m_editor.AssignAsset(entity, guid);
            }
        }
        ImGui::EndDragDropTarget();
    }

    if (renaming)
    {
        DrawRenameField(entity);
    }

    if (open)
    {
        scene.ForEachChild(entity, [&](Entity child) { DrawEntity(child); });
        ImGui::TreePop();
    }
}

void HierarchyPanel::DrawRenameField(Entity entity)
{
    Scene& scene = m_editor.GetScene();
    // Over the row's label.
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::SetCursorScreenPos(
        ImVec2(ImGui::GetItemRectMin().x + ImGui::GetTreeNodeToLabelSpacing(), ImGui::GetItemRectMin().y));
    if (m_editor.m_renameFocus)
    {
        m_renameBuffer = scene.GetEntityName(entity);
        ImGui::SetKeyboardFocusHere();
        m_editor.m_renameFocus = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool entered = InputString(
        "##rename", m_renameBuffer, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    const bool cancelled = ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (entered || (ImGui::IsItemDeactivated() && !cancelled))
    {
        const std::string& current = scene.GetEntityName(entity);
        if (!m_renameBuffer.empty() && m_renameBuffer != current)
        {
            m_editor.GetDocument().Execute(
                std::make_unique<RenameCommand>(scene.GetId(entity), current, m_renameBuffer));
        }
        m_editor.m_renaming = {};
    }
    else if (cancelled)
    {
        m_editor.m_renaming = {};
    }
}

void HierarchyPanel::HandleClick(Entity entity)
{
    Scene& scene = m_editor.GetScene();
    Selection& selection = m_editor.GetDocument().GetSelection();
    const EntityId id = scene.GetId(entity);
    const ImGuiIO& io = ImGui::GetIO();
    m_scrollTo = id; // the click made it visible already
    if (io.KeyCtrl)
    {
        selection.Toggle(id);
        m_rangeAnchor = id;
        return;
    }
    if (io.KeyShift && m_rangeAnchor)
    {
        const auto& order = m_lastVisibleOrder.empty() ? m_visibleOrder : m_lastVisibleOrder;
        const auto anchor = std::find(order.begin(), order.end(), m_rangeAnchor);
        const auto clicked = std::find(order.begin(), order.end(), id);
        if (anchor != order.end() && clicked != order.end())
        {
            std::vector<EntityId> range(std::min(anchor, clicked), std::max(anchor, clicked) + 1);
            // Keep the clicked object as the primary selection (last).
            std::erase(range, id);
            range.push_back(id);
            selection.Set(range);
            return;
        }
    }
    m_rangeAnchor = id;
    if (selection.Contains(id) && selection.Size() > 1)
    {
        m_pendingSingleSelect = id; // might be the start of a drag of the whole selection
        return;
    }
    selection.Set(id);
}

void HierarchyPanel::DrawContextMenu(Entity entity)
{
    Scene& scene = m_editor.GetScene();
    Selection& selection = m_editor.GetDocument().GetSelection();
    const EntityId id = scene.GetId(entity);
    if (!ImGui::BeginPopupContextItem())
    {
        return;
    }
    if (!selection.Contains(id))
    {
        selection.Set(id);
    }
    CreateMenuItems(m_editor, entity);
    ImGui::Separator();
    if (ImGui::MenuItem("Rename", "F2", false, selection.Size() == 1))
    {
        m_editor.BeginRename(id);
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
    {
        m_editor.DuplicateSelection();
    }
    if (ImGui::MenuItem("Delete", "Delete"))
    {
        m_editor.DeleteSelection();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Frame in Scene View", "F"))
    {
        m_editor.FrameSelection();
    }
    if (ImGui::MenuItem("Copy ID"))
    {
        ImGui::SetClipboardText(id.ToString().c_str());
    }
    ImGui::EndPopup();
}

void HierarchyPanel::HandleDrop(Entity target, DropZone zone)
{
    Scene& scene = m_editor.GetScene();
    const std::vector<Entity> dragged = m_editor.GetSelectedEntities();
    std::unique_ptr<ReparentCommand> command;
    switch (zone)
    {
    case DropZone::Inside:
        command = std::make_unique<ReparentCommand>(scene, dragged, target);
        break;
    case DropZone::Before:
        command = std::make_unique<ReparentCommand>(scene, dragged, scene.GetParent(target), target);
        break;
    case DropZone::After:
    {
        // Before the next sibling that isn't being moved, or at the end.
        Entity next = scene.GetNextSibling(target);
        while (next && std::find(dragged.begin(), dragged.end(), next) != dragged.end())
        {
            next = scene.GetNextSibling(next);
        }
        command = std::make_unique<ReparentCommand>(scene, dragged, scene.GetParent(target), next);
        break;
    }
    }
    if (command && !command->IsEmpty())
    {
        m_editor.GetDocument().Execute(std::move(command));
    }
}

} // namespace aether::editor
