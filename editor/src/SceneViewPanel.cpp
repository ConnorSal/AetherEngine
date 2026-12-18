#include <aether/core/Log.h>
#include <aether/math/Common.h>

#include "ImGuiRenderer.h"
#include "Panels.h"
#include <imgui_internal.h> // SeparatorEx

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace aether::editor
{
namespace
{

ImVec2 ToImVec(Vec2 v)
{
    return ImVec2(v.x, v.y);
}

Vec2 ToVec(ImVec2 v)
{
    return {v.x, v.y};
}

void DrawGizmoList(const GizmoDrawList& list, ImDrawList& drawList)
{
    for (const GizmoDrawList::Polygon& polygon : list.polygons)
    {
        ImVec2 points[4];
        for (u32 i = 0; i < polygon.count; ++i)
        {
            points[i] = ToImVec(polygon.points[i]);
        }
        drawList.AddConvexPolyFilled(points, static_cast<int>(polygon.count), polygon.color);
    }
    for (const GizmoDrawList::Line& line : list.lines)
    {
        drawList.AddLine(ToImVec(line.a), ToImVec(line.b), line.color, line.thickness);
    }
    for (const GizmoDrawList::Circle& circle : list.circles)
    {
        if (circle.filled)
        {
            drawList.AddCircleFilled(ToImVec(circle.center), circle.radius, circle.color, 32);
        }
        else
        {
            drawList.AddCircle(ToImVec(circle.center), circle.radius, circle.color, 64, circle.thickness);
        }
    }
}

void DrawWorldLine(const SceneView& view, ImDrawList& drawList, Vec3 a, Vec3 b, ImU32 color,
                   f32 thickness = 1.0f)
{
    Vec2 sa;
    Vec2 sb;
    if (view.ProjectSegment(a, b, sa, sb))
    {
        drawList.AddLine(ToImVec(sa), ToImVec(sb), color, thickness);
    }
}

constexpr ImU32 kSelectionColor = IM_COL32(255, 160, 40, 255);

} // namespace

SceneViewPanel::SceneViewPanel(Editor& editor)
    : m_editor(editor)
{
}

SceneViewPanel::~SceneViewPanel()
{
    if (m_target && m_editor.m_services.renderer && m_editor.m_services.renderer->IsInitialized())
    {
        if (m_editor.m_services.renderer->GetViewTarget() == m_target)
        {
            m_editor.m_services.renderer->SetViewTarget({});
        }
        m_editor.m_services.renderer->DestroyTexture(m_target);
    }
}

void SceneViewPanel::UpdateRenderTarget(u32 width, u32 height)
{
    render::Renderer* renderer = m_editor.m_services.renderer;
    if (!renderer || width == 0 || height == 0 ||
        (m_target && width == m_targetWidth && height == m_targetHeight))
    {
        return;
    }
    if (m_target)
    {
        renderer->DestroyTexture(m_target); // freed once the GPU is done with it
    }
    m_target = renderer->CreateRenderTarget(width, height, "Scene view");
    m_targetWidth = width;
    m_targetHeight = height;
}

void SceneViewPanel::Frame(std::span<const Entity> entities)
{
    const Scene& scene = m_editor.GetScene();
    std::optional<Aabb> bounds;
    if (!entities.empty())
    {
        bounds = ComputeWorldBounds(scene, entities, m_editor.GetMeshBoundsLookup());
    }
    else
    {
        // The whole scene.
        std::vector<Entity> all;
        scene.ForEachEntity([&](Entity e) { all.push_back(e); });
        bounds = ComputeWorldBounds(scene, all, m_editor.GetMeshBoundsLookup());
    }
    if (!bounds)
    {
        m_camera.LookAt({4.0f, 3.0f, 6.0f}, Vec3::Zero());
        return;
    }
    m_camera.Frame(bounds->Center(), std::max(Length(bounds->Extent()) * 0.5f, 0.5f));
}

void SceneViewPanel::DrawToolbar()
{
    const auto modeButton = [&](const char* label, GizmoMode mode, const char* tooltip)
    {
        const bool active = m_gizmo.mode == mode;
        if (active)
        {
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        }
        if (ImGui::Button(label))
        {
            m_gizmo.mode = mode;
        }
        if (active)
        {
            ImGui::PopStyleColor();
        }
        ImGui::SetItemTooltip("%s", tooltip);
        ImGui::SameLine();
    };
    modeButton("Move", GizmoMode::Translate, "Move gizmo (W)");
    modeButton("Rotate", GizmoMode::Rotate, "Rotate gizmo (E)");
    modeButton("Scale", GizmoMode::Scale, "Scale gizmo (R)");
    ImGui::SeparatorEx(ImGuiSeparatorFlags_Vertical);
    ImGui::SameLine();
    if (ImGui::Button(m_gizmo.space == GizmoSpace::World ? "World" : "Local"))
    {
        m_gizmo.space = m_gizmo.space == GizmoSpace::World ? GizmoSpace::Local : GizmoSpace::World;
    }
    ImGui::SetItemTooltip(
        "Gizmo axes: world or the object's own (X). Scaling always uses the object's axes.");
    ImGui::SameLine();
    if (ImGui::Button("Frame"))
    {
        m_editor.FrameSelection();
    }
    ImGui::SetItemTooltip("Frame the selection, or the whole scene (F)");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f * ImGui::GetStyle().FontScaleDpi);
    ImGui::SliderFloat("##speed", &m_camera.flySpeed, 0.5f, 50.0f, "Fly %.1f m/s",
                       ImGuiSliderFlags_Logarithmic);
    ImGui::SetItemTooltip("Fly speed (right mouse + W A S D). The mouse wheel changes it while flying.");
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    ImGui::SetItemTooltip(
        "Right mouse: look, + W A S D Q E: fly\nMiddle mouse: pan\nAlt + left mouse: orbit\n"
        "Wheel: zoom\nF: frame selection\nCtrl while dragging a gizmo: snap\nHelp > Controls for all");
}

void SceneViewPanel::Draw()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool open = ImGui::Begin(kSceneWindow, nullptr,
                                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    m_visible = open;
    if (!open)
    {
        ImGui::End();
        return;
    }

    // Cursor positions are relative to the window, which includes its tab bar: start below it.
    const ImVec2 contentStart = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(contentStart.x + ImGui::GetStyle().ItemSpacing.x,
                               contentStart.y + ImGui::GetStyle().ItemSpacing.y));
    DrawToolbar();
    ImGui::SetCursorPosX(0.0f);

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const u32 width = static_cast<u32>(std::max(available.x, 1.0f));
    const u32 height = static_cast<u32>(std::max(available.y, 1.0f));
    UpdateRenderTarget(width, height);
    m_aspect = static_cast<f32>(width) / static_cast<f32>(height);

    const ImVec2 size(static_cast<f32>(width), static_cast<f32>(height));
    if (m_target && m_editor.m_services.renderer)
    {
        const rhi::BindlessIndex index = m_editor.m_services.renderer->GetDevice().GetBindlessIndex(m_target);
        ImGui::Image(ImTextureRef(ImGuiRenderer::ToTextureId(index)), size);
    }
    else
    {
        ImGui::Dummy(size);
    }

    // An invisible button over the image takes the mouse, so dragging in the view never moves the window.
    ImGui::SetCursorScreenPos(imageMin);
    ImGui::InvisibleButton("##view", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();

    // Assets dropped on the view: models and meshes are placed where the mouse points on the ground (or at
    // the pivot when it points at the sky), materials and textures go onto the object under the mouse.
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload))
        {
            AssetGuid guid;
            std::memcpy(&guid, payload->Data, sizeof(AssetGuid));
            const SceneView dropView(m_camera.GetViewMatrix(), m_camera.GetProjectionMatrix(m_aspect),
                                     ToVec(imageMin), {size.x, size.y});
            const Vec2 mouse = ToVec(ImGui::GetIO().MousePos);
            const assets::AssetType type = m_editor.GetAssetType(guid);
            if (type == assets::AssetType::Model || type == assets::AssetType::Mesh)
            {
                const Ray ray = dropView.ScreenToRay(mouse);
                Vec3 position = m_camera.GetPivot();
                if (ray.direction.y < -1e-4f)
                {
                    const f32 t = -ray.origin.y / ray.direction.y;
                    if (t > 0.0f && t < 500.0f)
                    {
                        position = ray.At(t);
                    }
                }
                m_editor.InstantiateAsset(guid, {}, position);
            }
            else
            {
                const Entity target =
                    PickEntity(m_editor.GetScene(), dropView, mouse, m_editor.GetMeshBoundsLookup());
                if (!target || !m_editor.AssignAsset(target, guid))
                {
                    AE_LOG_INFO("Editor", "Drop {} onto an object with a Mesh Renderer or Sprite Renderer",
                                m_editor.GetAssetName(guid));
                }
            }
        }
        ImGui::EndDragDropTarget();
    }

    const SceneView view(m_camera.GetViewMatrix(), m_camera.GetProjectionMatrix(m_aspect), ToVec(imageMin),
                         {size.x, size.y});
    HandleCamera(view, hovered);
    // The camera may have moved: build the view again for picking and drawing.
    const SceneView current(m_camera.GetViewMatrix(), m_camera.GetProjectionMatrix(m_aspect), ToVec(imageMin),
                            {size.x, size.y});
    HandleGizmoAndPicking(current, hovered);

    ImDrawList& drawList = *ImGui::GetWindowDrawList();
    drawList.PushClipRect(imageMin, ImVec2(imageMin.x + size.x, imageMin.y + size.y), true);
    DrawOverlays(current, drawList);
    drawList.PopClipRect();

    ImGui::End();
}

void SceneViewPanel::HandleCamera(const SceneView& view, bool hovered)
{
    const ImGuiIO& io = ImGui::GetIO();
    const Vec2 delta = ToVec(io.MouseDelta);

    // Right mouse: look around, and fly with W A S D Q E.
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
    {
        m_navigating = true;
    }
    if (m_navigating && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
    {
        m_navigating = false;
    }
    if (m_navigating)
    {
        m_camera.Look(delta);
        Vec3 move;
        move.x = (ImGui::IsKeyDown(ImGuiKey_D) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.0f : 0.0f);
        move.y = (ImGui::IsKeyDown(ImGuiKey_E) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0f : 0.0f);
        move.z = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f);
        m_camera.Fly(move, io.DeltaTime, io.KeyShift);
        if (io.MouseWheel != 0.0f)
        {
            m_camera.flySpeed = std::clamp(m_camera.flySpeed * std::pow(1.2f, io.MouseWheel), 0.5f, 50.0f);
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        return;
    }

    // Middle mouse: pan.
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
    {
        m_panning = true;
    }
    if (m_panning)
    {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle))
        {
            m_panning = false;
        }
        else
        {
            m_camera.Pan(delta, view.GetViewportSize().y);
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
    }

    // Alt + left mouse: orbit.
    if (hovered && io.KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        m_orbiting = true;
    }
    if (m_orbiting)
    {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            m_orbiting = false;
        }
        else
        {
            m_camera.Orbit(delta);
        }
    }

    if (hovered && io.MouseWheel != 0.0f)
    {
        m_camera.Zoom(io.MouseWheel);
    }
}

void SceneViewPanel::HandleGizmoAndPicking(const SceneView& view, bool hovered)
{
    Scene& scene = m_editor.GetScene();
    SceneDocument& document = m_editor.GetDocument();
    const ImGuiIO& io = ImGui::GetIO();
    const std::vector<Entity> selected = m_editor.GetSelectedEntities();
    const Vec2 mouse = ToVec(io.MousePos);

    bool gizmoTookMouse = false;
    if (!selected.empty() && !m_navigating && !m_orbiting && !m_panning)
    {
        const Entity primary = selected.back();
        Vec3 position;
        Quat rotation;
        DecomposeWorld(scene.ComputeWorldMatrix(primary), position, rotation);

        GizmoInput input;
        input.mouse = mouse;
        input.mousePressed = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt;
        input.mouseDown = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        input.snap = io.KeyCtrl;
        GizmoDelta delta;
        bool started = false;
        bool finished = false;
        const bool dragging = m_gizmo.Update(view, position, rotation, input, delta, started, finished);
        if (started)
        {
            m_editor.m_inspector->CommitEdit();
            m_dragStarts = CaptureTransformStarts(scene, selected);
            m_dragChanges.clear();
            const refl::TypeId transform = refl::TypeIdOf<Transform>();
            for (const TransformStart& start : m_dragStarts)
            {
                m_dragChanges.push_back({start.entity,
                                         transform,
                                         CaptureComponent(scene, scene.FindById(start.entity), transform),
                                         {}});
            }
        }
        if (dragging || finished)
        {
            ApplyGizmoDelta(scene, m_dragStarts, m_gizmo.mode, delta);
            scene.UpdateWorldTransforms();
        }
        if (finished)
        {
            std::vector<ComponentChange> changes;
            const refl::TypeId transform = refl::TypeIdOf<Transform>();
            for (ComponentChange& change : m_dragChanges)
            {
                change.after = CaptureComponent(scene, scene.FindById(change.entity), transform);
                if (!(change.after == change.before))
                {
                    changes.push_back(std::move(change));
                }
            }
            if (!changes.empty())
            {
                static constexpr const char* kNames[] = {"Move", "Rotate", "Scale"};
                document.Push(std::make_unique<EditComponentsCommand>(kNames[static_cast<int>(m_gizmo.mode)],
                                                                      std::move(changes)));
            }
            m_dragStarts.clear();
            m_dragChanges.clear();
        }
        gizmoTookMouse = started || dragging || finished || m_gizmo.IsHovered();
    }
    else if (m_gizmo.IsActive())
    {
        m_gizmo.Cancel();
    }

    // Left click (press and release without dragging) on the view picks an object.
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && !gizmoTookMouse)
    {
        m_clickPending = true;
        m_clickStart = mouse;
    }
    if (m_clickPending && ImGui::IsMouseReleased(ImGuiMouseButton_Left))
    {
        m_clickPending = false;
        if (Length(mouse - m_clickStart) < 4.0f && view.Contains(mouse))
        {
            const Entity picked = PickEntity(scene, view, mouse, m_editor.GetMeshBoundsLookup());
            Selection& selection = document.GetSelection();
            if (io.KeyCtrl || io.KeyShift)
            {
                if (picked)
                {
                    selection.Toggle(scene.GetId(picked));
                }
            }
            else if (picked)
            {
                selection.Set(scene.GetId(picked));
            }
            else
            {
                selection.Clear();
            }
        }
    }
}

void SceneViewPanel::DrawGrid(const SceneView& view, ImDrawList& drawList)
{
    // Lines on the ground plane (y = 0) around the point the camera looks at, spaced to suit the distance.
    const f32 distance = std::max(std::abs(m_camera.GetPosition().y), m_camera.GetDistance() * 0.5f);
    const f32 step = std::pow(10.0f, std::floor(std::log10(std::max(distance, 1.0f) * 0.5f)));
    constexpr i32 kHalfLines = 30;
    const Vec3 pivot = m_camera.GetPivot();
    const f32 cx = std::round(pivot.x / step) * step;
    const f32 cz = std::round(pivot.z / step) * step;
    const f32 extent = step * kHalfLines;
    for (i32 i = -kHalfLines; i <= kHalfLines; ++i)
    {
        const f32 x = cx + static_cast<f32>(i) * step;
        const f32 z = cz + static_cast<f32>(i) * step;
        const bool majorX = std::fmod(std::abs(std::round(x / step)), 10.0f) < 0.5f;
        const bool majorZ = std::fmod(std::abs(std::round(z / step)), 10.0f) < 0.5f;
        const ImU32 colorX = std::abs(x) < step * 0.5f ? IM_COL32(66, 124, 240, 150) // the Z axis (x = 0)
                             : majorX                  ? IM_COL32(255, 255, 255, 55)
                                                       : IM_COL32(255, 255, 255, 25);
        const ImU32 colorZ = std::abs(z) < step * 0.5f ? IM_COL32(232, 64, 64, 150) // the X axis (z = 0)
                             : majorZ                  ? IM_COL32(255, 255, 255, 55)
                                                       : IM_COL32(255, 255, 255, 25);
        DrawWorldLine(view, drawList, {x, 0.0f, cz - extent}, {x, 0.0f, cz + extent}, colorX);
        DrawWorldLine(view, drawList, {cx - extent, 0.0f, z}, {cx + extent, 0.0f, z}, colorZ);
    }
}

void SceneViewPanel::DrawOverlays(const SceneView& view, ImDrawList& drawList)
{
    Scene& scene = m_editor.GetScene();
    const Selection& selection = m_editor.GetDocument().GetSelection();
    DrawGrid(view, drawList);

    // Icons for cameras and lights, which have nothing to draw in the scene.
    scene.ForEachEntity(
        [&](Entity entity)
        {
            if (!HasSceneIcon(scene, entity))
            {
                return;
            }
            const Mat4& world = scene.GetWorldMatrix(entity);
            const std::optional<Vec2> screen = view.WorldToScreen(TransformPoint(world, Vec3::Zero()));
            if (!screen)
            {
                return;
            }
            const bool selected = selection.Contains(scene.GetId(entity));
            const ImVec2 c = ToImVec(*screen);
            const ImU32 outline = selected ? kSelectionColor : IM_COL32(20, 20, 20, 200);
            if (scene.Has<Camera>(entity))
            {
                drawList.AddRectFilled(ImVec2(c.x - 9, c.y - 6), ImVec2(c.x + 4, c.y + 6),
                                       IM_COL32(200, 200, 210, 230), 2.0f);
                const ImVec2 lens[3] = {ImVec2(c.x + 4, c.y), ImVec2(c.x + 10, c.y - 6),
                                        ImVec2(c.x + 10, c.y + 6)};
                drawList.AddConvexPolyFilled(lens, 3, IM_COL32(200, 200, 210, 230));
                drawList.AddRect(ImVec2(c.x - 10, c.y - 7), ImVec2(c.x + 11, c.y + 7), outline, 2.0f,
                                 selected ? 2.0f : 1.0f);
            }
            else
            {
                const Light& light = scene.Get<Light>(entity);
                const ImU32 color = IM_COL32(static_cast<int>(std::min(light.color.x, 1.0f) * 255),
                                             static_cast<int>(std::min(light.color.y, 1.0f) * 255),
                                             static_cast<int>(std::min(light.color.z, 1.0f) * 200 + 40), 240);
                drawList.AddCircleFilled(c, 6.0f, color, 16);
                for (int ray = 0; ray < 8; ++ray)
                {
                    const f32 a = math::kTwoPi * static_cast<f32>(ray) / 8.0f;
                    drawList.AddLine(ImVec2(c.x + std::cos(a) * 8.0f, c.y + std::sin(a) * 8.0f),
                                     ImVec2(c.x + std::cos(a) * 11.0f, c.y + std::sin(a) * 11.0f), color,
                                     1.5f);
                }
                drawList.AddCircle(c, 7.0f, outline, 16, selected ? 2.0f : 1.0f);
            }
        });

    // The selection: mesh boxes, light directions and camera view cones.
    const MeshBoundsLookup bounds = m_editor.GetMeshBoundsLookup();
    for (const Entity entity : m_editor.GetSelectedEntities())
    {
        const Mat4& world = scene.GetWorldMatrix(entity);
        const Vec3 origin = TransformPoint(world, Vec3::Zero());
        if (const MeshRenderer* mesh = scene.TryGet<MeshRenderer>(entity))
        {
            if (const std::optional<Aabb> box = bounds(mesh->mesh))
            {
                Vec3 corners[8];
                for (u32 i = 0; i < 8; ++i)
                {
                    corners[i] = TransformPoint(world, {(i & 1) ? box->max.x : box->min.x,
                                                        (i & 2) ? box->max.y : box->min.y,
                                                        (i & 4) ? box->max.z : box->min.z});
                }
                static constexpr u32 kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                                      {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
                for (const auto& edge : kEdges)
                {
                    DrawWorldLine(view, drawList, corners[edge[0]], corners[edge[1]], kSelectionColor, 1.5f);
                }
            }
        }
        if (const Light* light = scene.TryGet<Light>(entity))
        {
            const Vec3 forward = Normalize(TransformDirection(world, {0.0f, 0.0f, -1.0f}));
            const f32 length = light->type == LightType::Directional ? 2.0f : std::max(light->range, 0.1f);
            DrawWorldLine(view, drawList, origin, origin + forward * length, IM_COL32(255, 230, 120, 220),
                          2.0f);
        }
        if (const Camera* camera = scene.TryGet<Camera>(entity))
        {
            // Four lines out along the edges of the camera's view, two units deep (16:9, like most screens).
            Vec3 position;
            Quat rotation;
            DecomposeWorld(world, position, rotation);
            const f32 halfHeight = std::tan(math::ToRadians(camera->fieldOfView) * 0.5f);
            const f32 halfWidth = halfHeight * (16.0f / 9.0f);
            constexpr f32 kDepth = 2.0f;
            Vec3 ends[4];
            for (int i = 0; i < 4; ++i)
            {
                const f32 sx = (i == 0 || i == 3) ? -1.0f : 1.0f;
                const f32 sy = i < 2 ? 1.0f : -1.0f;
                ends[i] = position + rotation * (Vec3{sx * halfWidth, sy * halfHeight, -1.0f} * kDepth);
                DrawWorldLine(view, drawList, origin, ends[i], IM_COL32(220, 220, 230, 200));
            }
            for (int i = 0; i < 4; ++i)
            {
                DrawWorldLine(view, drawList, ends[i], ends[(i + 1) % 4], IM_COL32(220, 220, 230, 200));
            }
        }
    }

    // The gizmo on the primary selection.
    const std::vector<Entity> selected = m_editor.GetSelectedEntities();
    if (!selected.empty())
    {
        Vec3 position;
        Quat rotation;
        DecomposeWorld(scene.ComputeWorldMatrix(selected.back()), position, rotation);
        m_gizmoDraw.Clear();
        m_gizmo.Draw(view, position, rotation, m_gizmoDraw);
        DrawGizmoList(m_gizmoDraw, drawList);
    }

    // A hint in the corner.
    const Vec2 min = view.GetViewportMin();
    drawList.AddText(ImVec2(min.x + 8.0f, min.y + 6.0f), IM_COL32(255, 255, 255, 110),
                     m_navigating
                         ? "Flying: W A S D Q E, Shift faster, wheel changes speed"
                         : "Right mouse: look   Middle: pan   Alt+Left: orbit   Wheel: zoom   F: frame");
}

void SceneViewPanel::Submit()
{
    render::Renderer* renderer = m_editor.m_services.renderer;
    SceneRenderer* sceneRenderer = m_editor.m_services.sceneRenderer;
    if (!renderer || !sceneRenderer)
    {
        return;
    }
    renderer->SetViewTarget(m_target);
    if (!m_visible || !m_target)
    {
        m_editor.GetScene().UpdateWorldTransforms();
        return;
    }
    render::Camera camera;
    camera.view = m_camera.GetViewMatrix();
    camera.projection = m_camera.GetProjectionMatrix(m_aspect);
    camera.position = m_camera.GetPosition();
    sceneRenderer->Submit(m_editor.GetScene(), &camera);
}

} // namespace aether::editor
