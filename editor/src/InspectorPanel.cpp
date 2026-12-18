#include <aether/math/Common.h>
#include <aether/reflection/Serialize.h>
#include <aether/reflection/Yaml.h>
#include <aether/scene/SceneSerializer.h>

#include "ImGuiRenderer.h"
#include "Panels.h"
#include <imgui_internal.h> // ImGuiItemFlags_MixedValue helpers

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <new>

namespace aether::editor
{
namespace
{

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

f32 LinearToSrgb(f32 c)
{
    c = std::max(c, 0.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

f32 SrgbToLinear(f32 c)
{
    c = std::max(c, 0.0f);
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

// Speed of DragFloat for a value: finer for small numbers.
f32 DragSpeed(f32 value)
{
    return std::max(std::abs(value) * 0.01f, 0.01f);
}

bool IsCompound(const refl::FieldInfo& field)
{
    return field.type.kind == refl::FieldKind::List || field.type.kind == refl::FieldKind::Struct;
}

const refl::TypeRegistry& Registry()
{
    return refl::TypeRegistry::Global();
}

} // namespace

std::string PrettyName(std::string_view name)
{
    // Script components are named by their C# full name ("HelloScripts.Rotator"): show the class name.
    if (const usize dot = name.rfind('.'); dot != std::string_view::npos && dot + 1 < name.size())
    {
        name = name.substr(dot + 1);
    }
    std::string result;
    result.reserve(name.size() + 4);
    for (usize i = 0; i < name.size(); ++i)
    {
        const char c = name[i];
        if (i == 0)
        {
            result += static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
            continue;
        }
        const char previous = name[i - 1];
        const bool upper = c >= 'A' && c <= 'Z';
        const bool previousLower =
            (previous >= 'a' && previous <= 'z') || (previous >= '0' && previous <= '9');
        if (upper && previousLower)
        {
            result += ' ';
        }
        result += c;
    }
    return result;
}

struct InspectorPanel::FieldContext
{
    std::span<const Entity> entities;       // empty: scene settings
    std::vector<refl::DataNode> serialized; // every selected object's component, for "mixed value" display
    EntityId primary;
    u32 depth = 0; // nesting inside structs and lists
};

InspectorPanel::~InspectorPanel()
{
    ReleaseScratch();
}

void InspectorPanel::OnTypesChanging()
{
    CommitEdit();
    ReleaseScratch();
}

void InspectorPanel::ReleaseScratch()
{
    if (m_scratchType && m_scratchObject)
    {
        m_scratchType->Destruct(m_scratchObject);
    }
    m_scratchType = nullptr;
    m_scratchObject = nullptr;
}

void InspectorPanel::Draw()
{
    const Selection& selection = m_editor.GetDocument().GetSelection();
    if (m_editing && selection.GetVersion() != m_editSelectionVersion)
    {
        CommitEdit();
    }

    if (ImGui::Begin(kInspectorWindow))
    {
        const std::vector<Entity> entities = m_editor.GetSelectedEntities();
        if (entities.empty() && m_editor.GetSelectedAsset())
        {
            DrawAsset(m_editor.GetSelectedAsset());
        }
        else if (entities.empty())
        {
            DrawSceneSettings();
        }
        else
        {
            DrawName(entities);
            Scene& scene = m_editor.GetScene();

            // Components every selected object has: Transform first, then by name.
            std::vector<const refl::TypeInfo*> shared;
            usize notShared = 0;
            scene.ForEachPool(
                [&](const IComponentPool& pool)
                {
                    const bool any =
                        std::any_of(entities.begin(), entities.end(), [&](Entity e) { return pool.Has(e); });
                    const bool all =
                        std::all_of(entities.begin(), entities.end(), [&](Entity e) { return pool.Has(e); });
                    if (all)
                    {
                        shared.push_back(&pool.GetType());
                    }
                    else if (any)
                    {
                        ++notShared;
                    }
                });
            std::sort(shared.begin(), shared.end(),
                      [](const refl::TypeInfo* a, const refl::TypeInfo* b)
                      {
                          const bool aTransform = a->name == Transform::kTypeName;
                          const bool bTransform = b->name == Transform::kTypeName;
                          return aTransform != bTransform ? aTransform : a->name < b->name;
                      });
            for (const refl::TypeInfo* type : shared)
            {
                DrawComponent(*type, entities);
            }
            if (notShared > 0)
            {
                ImGui::Spacing();
                ImGui::TextDisabled("%u component%s not on every selected object %s hidden.",
                                    static_cast<unsigned>(notShared), notShared == 1 ? "" : "s",
                                    notShared == 1 ? "is" : "are");
            }

            // Components from the file that this program doesn't know: shown, kept when saving.
            if (entities.size() == 1)
            {
                if (const refl::DataNode* unknown = scene.GetUnknownComponents(entities[0]))
                {
                    for (usize i = 0; i < unknown->Size(); ++i)
                    {
                        ImGui::BeginDisabled();
                        ImGui::CollapsingHeader(unknown->KeyAt(i).c_str(), ImGuiTreeNodeFlags_Leaf);
                        ImGui::EndDisabled();
                        ImGui::SetItemTooltip(
                            "This program doesn't know this component (a script that isn't loaded?).\n"
                            "It is kept unchanged when the scene is saved.");
                    }
                }
            }
            ImGui::Spacing();
            DrawAddComponent(entities);
        }
    }
    ImGui::End();

    // An edit ends when no widget is being dragged or typed in any more.
    if (m_editing && !ImGui::IsAnyItemActive())
    {
        CommitEdit();
    }
}

void InspectorPanel::DrawName(std::span<const Entity> entities)
{
    Scene& scene = m_editor.GetScene();
    if (entities.size() > 1)
    {
        ImGui::Text("%u objects selected", static_cast<unsigned>(entities.size()));
        ImGui::Separator();
        return;
    }
    const Entity entity = entities[0];
    const EntityId id = scene.GetId(entity);
    ImGui::SetNextItemWidth(-FLT_MIN);
    // The text follows the object's name, except while it is being typed in.
    if (ImGui::GetActiveID() != ImGui::GetID("##name"))
    {
        m_nameBuffer = scene.GetEntityName(entity);
        m_nameBufferFor = id;
    }
    InputString("##name", m_nameBuffer);
    if (ImGui::IsItemDeactivatedAfterEdit() && m_nameBufferFor == id && !m_nameBuffer.empty() &&
        m_nameBuffer != scene.GetEntityName(entity))
    {
        m_editor.GetDocument().Execute(
            std::make_unique<RenameCommand>(id, scene.GetEntityName(entity), m_nameBuffer));
    }
    ImGui::TextDisabled("ID %s", id.ToString().c_str());
    ImGui::Separator();
}

void InspectorPanel::DrawSceneSettings()
{
    Scene& scene = m_editor.GetScene();
    ImGui::TextDisabled("Nothing selected. Scene settings:");
    ImGui::Separator();
    const refl::TypeInfo* type = Registry().Get<SceneSettings>();
    if (!type)
    {
        return;
    }
    SceneSettings copy = scene.GetSettings();
    FieldContext context;
    if (ImGui::BeginTable("settings", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        if (DrawFields(type->fields, &copy, context, "settings"))
        {
            BeginSettingsEdit();
            scene.GetSettings() = copy;
        }
        ImGui::EndTable();
    }
}

void InspectorPanel::DrawComponent(const refl::TypeInfo& type, std::span<const Entity> entities)
{
    Scene& scene = m_editor.GetScene();
    IComponentPool* pool = scene.FindPool(type.id);
    if (!pool)
    {
        return;
    }
    ImGui::PushID(type.name.c_str());
    const bool isTransform = type.name == Transform::kTypeName;
    const bool open = ImGui::CollapsingHeader(
        PrettyName(type.name).c_str(), ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap);

    // The component menu: on right click, and on the "..." button at the end of the header.
    bool openMenu = ImGui::IsItemClicked(ImGuiMouseButton_Right);
    const ImVec2 headerMax = ImGui::GetItemRectMax();
    const ImVec2 headerMin = ImGui::GetItemRectMin();
    ImGui::SameLine();
    const f32 buttonWidth = ImGui::CalcTextSize("...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetCursorScreenPos(
        ImVec2(headerMax.x - buttonWidth - ImGui::GetStyle().FramePadding.x,
               headerMin.y + (headerMax.y - headerMin.y - ImGui::GetTextLineHeight()) * 0.5f));
    if (ImGui::SmallButton("..."))
    {
        openMenu = true;
    }
    if (openMenu)
    {
        ImGui::OpenPopup("ComponentMenu");
    }
    if (ImGui::BeginPopup("ComponentMenu"))
    {
        if (ImGui::MenuItem("Reset to Defaults"))
        {
            CommitEdit();
            std::vector<ComponentChange> changes;
            std::vector<std::byte> defaults(type.size + type.alignment);
            void* aligned = defaults.data();
            usize space = defaults.size();
            aligned = std::align(type.alignment, type.size, aligned, space);
            type.Construct(aligned);
            const SceneEntityResolver resolver(scene);
            refl::SerializeContext serializeContext;
            serializeContext.entities = &resolver;
            const refl::DataNode defaultData = refl::SerializeObject(type, aligned, serializeContext);
            type.Destruct(aligned);
            for (const Entity entity : entities)
            {
                changes.push_back(
                    {scene.GetId(entity), type.id, CaptureComponent(scene, entity, type.id), defaultData});
            }
            m_editor.GetDocument().Execute(std::make_unique<EditComponentsCommand>(
                std::format("Reset {}", type.name), std::move(changes)));
        }
        if (ImGui::MenuItem("Remove Component", nullptr, false, !isTransform))
        {
            CommitEdit();
            auto command = std::make_unique<RemoveComponentCommand>(scene, entities, type.id);
            if (!command->IsEmpty())
            {
                m_editor.GetDocument().Execute(std::move(command));
            }
        }
        if (isTransform)
        {
            ImGui::TextDisabled("Every game object keeps its Transform.");
        }
        ImGui::EndPopup();
    }

    if (open && !type.fields.empty())
    {
        // Draw on a copy of the primary object's component; changed fields go to every selected object.
        const Entity primary = entities.back();
        ReleaseScratch();
        m_scratch.resize(type.size + type.alignment);
        void* aligned = m_scratch.data();
        usize space = m_scratch.size();
        aligned = std::align(std::max<usize>(type.alignment, 1), type.size, aligned, space);
        type.Construct(aligned);
        type.Copy(aligned, pool->GetRaw(primary));
        m_scratchType = &type;
        m_scratchObject = aligned;

        FieldContext context;
        context.entities = entities;
        context.primary = scene.GetId(primary);
        if (entities.size() > 1)
        {
            const SceneEntityResolver resolver(scene);
            refl::SerializeContext serializeContext;
            serializeContext.entities = &resolver;
            for (const Entity entity : entities)
            {
                context.serialized.push_back(
                    refl::SerializeObject(type, pool->GetRaw(entity), serializeContext));
            }
        }

        if (ImGui::BeginTable("fields", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            for (const refl::FieldInfo& field : type.fields)
            {
                if (field.Has(refl::FieldFlags::HideInInspector))
                {
                    continue;
                }
                // One top-level field at a time, so only the field that changed is copied to the others.
                if (!DrawFields(std::span<const refl::FieldInfo>(&field, 1), aligned, context,
                                std::format("{}.{}", context.primary.ToString(), type.name)))
                {
                    continue;
                }
                BeginEdit(type, entities);
                const SceneEntityResolver resolver(scene);
                refl::SerializeContext serializeContext;
                serializeContext.entities = &resolver;
                const refl::DataNode source = refl::SerializeObject(type, aligned, serializeContext);
                const refl::DataNode* value = source.Find(field.name);
                for (const Entity entity : entities)
                {
                    refl::DataNode target =
                        refl::SerializeObject(type, pool->GetRaw(entity), serializeContext);
                    if (value)
                    {
                        target.Set(field.name, *value);
                    }
                    RestoreComponent(scene, entity, type.id, target);
                }
            }
            ImGui::EndTable();
        }
        ReleaseScratch();
    }
    ImGui::PopID();
}

bool InspectorPanel::DrawFields(std::span<const refl::FieldInfo> fields, void* object, FieldContext& context,
                                const std::string& path)
{
    bool changed = false;
    for (const refl::FieldInfo& field : fields)
    {
        if (field.Has(refl::FieldFlags::HideInInspector))
        {
            continue;
        }
        void* value = field.Get(object);
        const std::string label = PrettyName(field.name);
        const std::string fieldPath = path + "." + field.name;
        ImGui::PushID(field.name.c_str());
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::BeginDisabled(field.Has(refl::FieldFlags::ReadOnly));

        if (IsCompound(field))
        {
            const bool open = ImGui::TreeNodeEx(
                "##node", ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_FramePadding, "%s",
                label.c_str());
            if (!field.tooltip.empty())
            {
                ImGui::SetItemTooltip("%s", field.tooltip.c_str());
            }
            if (field.type.kind == refl::FieldKind::List)
            {
                ImGui::TableSetColumnIndex(1);
                const usize count = field.list.size(value);
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%u item%s", static_cast<unsigned>(count), count == 1 ? "" : "s");
                ImGui::SameLine();
                if (ImGui::SmallButton("+"))
                {
                    field.list.resize(value, count + 1);
                    changed = true;
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(count == 0);
                if (ImGui::SmallButton("-"))
                {
                    field.list.resize(value, count - 1);
                    changed = true;
                }
                ImGui::EndDisabled();
            }
            if (open)
            {
                if (field.type.kind == refl::FieldKind::Struct)
                {
                    if (const refl::TypeInfo* nested = Registry().Find(field.type.structType))
                    {
                        ++context.depth;
                        changed |= DrawFields(nested->fields, value, context, fieldPath);
                        --context.depth;
                    }
                }
                else
                {
                    const usize count = field.list.size(value);
                    for (usize i = 0; i < count; ++i)
                    {
                        ImGui::PushID(static_cast<int>(i));
                        void* element = field.list.at(value, i);
                        const std::string elementLabel = std::format("Element {}", i);
                        if (field.element.kind == refl::FieldKind::Struct)
                        {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            if (ImGui::TreeNodeEx("##element",
                                                  ImGuiTreeNodeFlags_SpanAllColumns |
                                                      ImGuiTreeNodeFlags_FramePadding,
                                                  "%s", elementLabel.c_str()))
                            {
                                if (const refl::TypeInfo* nested = Registry().Find(field.element.structType))
                                {
                                    ++context.depth;
                                    changed |= DrawFields(nested->fields, element, context,
                                                          std::format("{}[{}]", fieldPath, i));
                                    --context.depth;
                                }
                                ImGui::TreePop();
                            }
                        }
                        else
                        {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            ImGui::AlignTextToFramePadding();
                            ImGui::Indent();
                            ImGui::TextUnformatted(elementLabel.c_str());
                            ImGui::Unindent();
                            ImGui::TableSetColumnIndex(1);
                            ImGui::SetNextItemWidth(-FLT_MIN);
                            changed |= DrawValue("##value", field.element, nullptr, element, context,
                                                 std::format("{}[{}]", fieldPath, i));
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::TreePop();
            }
        }
        else
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label.c_str());
            if (!field.tooltip.empty())
            {
                ImGui::SetItemTooltip("%s", field.tooltip.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::SetNextItemWidth(-FLT_MIN);

            // Several objects with different values: show the field as mixed.
            bool mixed = false;
            if (context.depth == 0 && context.serialized.size() > 1)
            {
                const refl::DataNode* first = context.serialized[0].Find(field.name);
                for (usize i = 1; i < context.serialized.size() && !mixed; ++i)
                {
                    const refl::DataNode* other = context.serialized[i].Find(field.name);
                    mixed = !first || !other || !(*first == *other);
                }
            }
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, mixed);
            changed |= DrawValue("##value", field.type, &field, value, context, fieldPath);
            ImGui::PopItemFlag();
        }
        ImGui::EndDisabled();
        ImGui::PopID();
    }
    return changed;
}

bool InspectorPanel::DrawValue(const char* id, const refl::ValueType& type, const refl::FieldInfo* field,
                               void* value, FieldContext& context, const std::string& path)
{
    const bool hasRange = field && field->Has(refl::FieldFlags::HasRange);
    const bool isColor = field && field->Has(refl::FieldFlags::Color);
    switch (type.kind)
    {
    case refl::FieldKind::Bool:
        return ImGui::Checkbox(id, static_cast<bool*>(value));

    case refl::FieldKind::I32:
    {
        auto* v = static_cast<i32*>(value);
        if (hasRange)
        {
            return ImGui::SliderInt(id, v, static_cast<int>(field->rangeMin),
                                    static_cast<int>(field->rangeMax));
        }
        return ImGui::DragInt(id, v, 0.2f);
    }

    case refl::FieldKind::U32:
    {
        auto* v = static_cast<u32*>(value);
        const u32 minimum = hasRange ? static_cast<u32>(std::max(field->rangeMin, 0.0f)) : 0u;
        const u32 maximum = hasRange ? static_cast<u32>(std::max(field->rangeMax, 0.0f)) : 0xFFFFFFFFu;
        return ImGui::DragScalar(id, ImGuiDataType_U32, v, 0.2f, &minimum, &maximum);
    }

    case refl::FieldKind::F32:
    {
        auto* v = static_cast<f32*>(value);
        if (hasRange)
        {
            return ImGui::SliderFloat(id, v, field->rangeMin, field->rangeMax, "%.3f");
        }
        return ImGui::DragFloat(id, v, DragSpeed(*v), 0.0f, 0.0f, "%.3f");
    }

    case refl::FieldKind::String:
        return InputString(id, *static_cast<std::string*>(value));

    case refl::FieldKind::Vec2:
    {
        auto* v = static_cast<Vec2*>(value);
        return ImGui::DragFloat2(id, &v->x, DragSpeed(std::max(std::abs(v->x), std::abs(v->y))), 0.0f, 0.0f,
                                 "%.3f");
    }

    case refl::FieldKind::Vec3:
    {
        auto* v = static_cast<Vec3*>(value);
        if (isColor)
        {
            // Stored linear, edited as the sRGB colour people pick.
            f32 srgb[3] = {LinearToSrgb(v->x), LinearToSrgb(v->y), LinearToSrgb(v->z)};
            if (ImGui::ColorEdit3(id, srgb, ImGuiColorEditFlags_Float))
            {
                *v = {SrgbToLinear(srgb[0]), SrgbToLinear(srgb[1]), SrgbToLinear(srgb[2])};
                return true;
            }
            return false;
        }
        const f32 largest = std::max({std::abs(v->x), std::abs(v->y), std::abs(v->z)});
        return ImGui::DragFloat3(id, &v->x, DragSpeed(largest), 0.0f, 0.0f, "%.3f");
    }

    case refl::FieldKind::Vec4:
    {
        auto* v = static_cast<Vec4*>(value);
        if (isColor)
        {
            f32 srgb[4] = {LinearToSrgb(v->x), LinearToSrgb(v->y), LinearToSrgb(v->z), v->w};
            if (ImGui::ColorEdit4(id, srgb, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_AlphaBar))
            {
                *v = {SrgbToLinear(srgb[0]), SrgbToLinear(srgb[1]), SrgbToLinear(srgb[2]), srgb[3]};
                return true;
            }
            return false;
        }
        const f32 largest = std::max({std::abs(v->x), std::abs(v->y), std::abs(v->z), std::abs(v->w)});
        return ImGui::DragFloat4(id, &v->x, DragSpeed(largest), 0.0f, 0.0f, "%.3f");
    }

    case refl::FieldKind::Quat:
    {
        // Shown as pitch, yaw and roll in degrees.
        auto* q = static_cast<Quat*>(value);
        const std::string key = path;
        EulerCache& cache = m_eulerCache[key];
        if (std::abs(Dot(cache.rotation, *q)) < 0.99999f)
        {
            const Vec3 radians = q->ToEuler();
            cache.degrees = {math::ToDegrees(radians.x), math::ToDegrees(radians.y),
                             math::ToDegrees(radians.z)};
            cache.rotation = *q;
        }
        Vec3 degrees = cache.degrees;
        if (ImGui::DragFloat3(id, &degrees.x, 0.5f, 0.0f, 0.0f, "%.2f"))
        {
            *q = Normalize(Quat::FromEuler(math::ToRadians(degrees.x), math::ToRadians(degrees.y),
                                           math::ToRadians(degrees.z)));
            cache.degrees = degrees;
            cache.rotation = *q;
            return true;
        }
        ImGui::SetItemTooltip("Pitch (X), yaw (Y) and roll (Z) in degrees");
        return false;
    }

    case refl::FieldKind::Enum:
    {
        const refl::EnumInfo* info = type.enumInfo;
        if (!info)
        {
            ImGui::TextDisabled("(unknown enum)");
            return false;
        }
        const i64 current = info->Read(value);
        const refl::EnumValue* currentValue = info->FindByValue(current);
        const std::string preview = currentValue ? PrettyName(currentValue->name) : std::to_string(current);
        bool changed = false;
        if (ImGui::BeginCombo(id, preview.c_str()))
        {
            for (const refl::EnumValue& option : info->values)
            {
                const bool selected = option.value == current;
                if (ImGui::Selectable(PrettyName(option.name).c_str(), selected) && !selected)
                {
                    info->Write(value, option.value);
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }

    case refl::FieldKind::Asset:
        return DrawAssetField(id, field, *static_cast<AssetRef*>(value));

    case refl::FieldKind::Entity:
    {
        Scene& scene = m_editor.GetScene();
        auto* target = static_cast<Entity*>(value);
        const bool alive = scene.IsAlive(*target);
        const std::string preview = alive ? scene.GetEntityName(*target) : "None";
        bool changed = false;
        if (ImGui::BeginCombo(id, preview.c_str()))
        {
            if (ImGui::Selectable("None", !alive) && *target)
            {
                *target = {};
                changed = true;
            }
            scene.ForEachEntity(
                [&](Entity entity)
                {
                    u32 depth = 0;
                    for (Entity p = scene.GetParent(entity); p; p = scene.GetParent(p))
                    {
                        ++depth;
                    }
                    ImGui::PushID(static_cast<int>(entity.value));
                    const std::string label = std::string(depth * 2, ' ') + scene.GetEntityName(entity);
                    if (ImGui::Selectable(label.c_str(), entity == *target) && entity != *target)
                    {
                        *target = entity;
                        changed = true;
                    }
                    ImGui::PopID();
                });
            ImGui::EndCombo();
        }
        // Drop a game object from the Hierarchy onto the field.
        if (ImGui::BeginDragDropTarget())
        {
            if (ImGui::AcceptDragDropPayload(kEntityPayload))
            {
                const EntityId dropped = m_editor.GetDocument().GetSelection().GetPrimary();
                if (const Entity entity = scene.FindById(dropped); entity && entity != *target)
                {
                    *target = entity;
                    changed = true;
                }
            }
            ImGui::EndDragDropTarget();
        }
        return changed;
    }

    case refl::FieldKind::Struct:
    case refl::FieldKind::List:
        break; // drawn as rows by DrawFields
    }
    (void)context;
    return false;
}

void InspectorPanel::DrawAddComponent(std::span<const Entity> entities)
{
    Scene& scene = m_editor.GetScene();
    const f32 width = std::min(ImGui::GetContentRegionAvail().x, 260.0f * ImGui::GetStyle().FontScaleDpi);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * 0.5f);
    if (ImGui::Button("Add Component", ImVec2(width, 0.0f)))
    {
        ImGui::OpenPopup("AddComponent");
    }
    if (!ImGui::BeginPopup("AddComponent"))
    {
        return;
    }
    static ImGuiTextFilter filter;
    if (ImGui::IsWindowAppearing())
    {
        filter.Clear();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(220.0f * ImGui::GetStyle().FontScaleDpi);
    filter.DrawWithHint("##search", "Search");

    std::vector<const ComponentType*> types;
    ComponentRegistry::Global().ForEach(
        [&](const ComponentType& type)
        {
            if (type.info->name == Transform::kTypeName || !filter.PassFilter(type.info->name.c_str()))
            {
                return;
            }
            const IComponentPool* pool = scene.FindPool(type.info->id);
            const bool all =
                pool && std::all_of(entities.begin(), entities.end(), [&](Entity e) { return pool->Has(e); });
            if (!all)
            {
                types.push_back(&type);
            }
        });
    std::sort(types.begin(), types.end(),
              [](const ComponentType* a, const ComponentType* b) { return a->info->name < b->info->name; });
    if (types.empty())
    {
        ImGui::TextDisabled("No more components to add.");
    }
    for (const ComponentType* type : types)
    {
        if (ImGui::Selectable(PrettyName(type->info->name).c_str()))
        {
            CommitEdit();
            auto command = std::make_unique<AddComponentCommand>(scene, entities, type->info->id);
            if (!command->IsEmpty())
            {
                m_editor.GetDocument().Execute(std::move(command));
            }
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

void InspectorPanel::BeginEdit(const refl::TypeInfo& type, std::span<const Entity> entities)
{
    if (m_editing && !m_editingSettings && m_editType == type.id)
    {
        return;
    }
    CommitEdit();
    Scene& scene = m_editor.GetScene();
    m_editing = true;
    m_editingSettings = false;
    m_editType = type.id;
    m_editName = std::format("Edit {}", PrettyName(type.name));
    m_editSelectionVersion = m_editor.GetDocument().GetSelection().GetVersion();
    m_editChanges.clear();
    for (const Entity entity : entities)
    {
        m_editChanges.push_back({scene.GetId(entity), type.id, CaptureComponent(scene, entity, type.id), {}});
    }
}

void InspectorPanel::BeginSettingsEdit()
{
    if (m_editing && m_editingSettings)
    {
        return;
    }
    CommitEdit();
    m_editing = true;
    m_editingSettings = true;
    m_editSelectionVersion = m_editor.GetDocument().GetSelection().GetVersion();
    m_settingsBefore = refl::Serialize(m_editor.GetScene().GetSettings());
}

void InspectorPanel::CommitEdit()
{
    if (!m_editing)
    {
        return;
    }
    m_editing = false;
    Scene& scene = m_editor.GetScene();
    if (m_editingSettings)
    {
        refl::DataNode after = refl::Serialize(scene.GetSettings());
        if (!(after == m_settingsBefore))
        {
            m_editor.GetDocument().Push(
                std::make_unique<EditSceneSettingsCommand>(std::move(m_settingsBefore), std::move(after)));
        }
        return;
    }
    std::vector<ComponentChange> changes;
    for (ComponentChange& change : m_editChanges)
    {
        const Entity entity = scene.FindById(change.entity);
        if (!entity)
        {
            continue;
        }
        change.after = CaptureComponent(scene, entity, change.type);
        if (!(change.after == change.before))
        {
            changes.push_back(std::move(change));
        }
    }
    m_editChanges.clear();
    if (!changes.empty())
    {
        m_editor.GetDocument().Push(std::make_unique<EditComponentsCommand>(m_editName, std::move(changes)));
    }
}

// Assets ----------------------------------------------------------------------------------------------------

bool InspectorPanel::DrawAssetField(const char* id, const refl::FieldInfo* field, AssetRef& asset)
{
    const std::string wanted = field ? field->assetType : std::string();
    bool changed = false;
    const std::string preview = asset.IsSet() ? m_editor.GetAssetName(asset.guid) : "None";
    const f32 buttonWidth = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(std::max(ImGui::GetContentRegionAvail().x - buttonWidth - 4.0f, 40.0f));
    if (ImGui::BeginCombo(id, preview.c_str(), ImGuiComboFlags_HeightLarge))
    {
        if (ImGui::IsWindowAppearing())
        {
            m_assetSearch.clear();
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        InputString("##search", m_assetSearch);
        if (ImGui::Selectable("None", !asset.IsSet()) && asset.IsSet())
        {
            asset = {};
            changed = true;
        }
        for (const AssetChoice& choice : ListAssetChoices(m_editor.GetAssets(), wanted))
        {
            if (!MatchesSearch(choice.name, m_assetSearch))
            {
                continue;
            }
            ImGui::PushID(choice.guid.ToString().c_str());
            if (ImGui::Selectable(choice.name.c_str(), choice.guid == asset.guid) &&
                choice.guid != asset.guid)
            {
                asset = AssetRef(choice.guid);
                changed = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    // Drop an asset from the Assets panel onto the field.
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload* payload =
                ImGui::AcceptDragDropPayload(kAssetPayload, ImGuiDragDropFlags_AcceptBeforeDelivery))
        {
            AssetGuid guid;
            std::memcpy(&guid, payload->Data, sizeof(AssetGuid));
            if (payload->IsDelivery() && IsAssetTypeAccepted(wanted, m_editor.GetAssetType(guid)))
            {
                asset = AssetRef(guid);
                changed = true;
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (asset.IsSet())
    {
        ImGui::SetItemTooltip("%s\nGUID %s", m_editor.GetAssetName(asset.guid).c_str(),
                              asset.guid.ToString().c_str());
    }
    ImGui::SameLine(0.0f, 4.0f);
    ImGui::BeginDisabled(!asset.IsSet() || builtin::IsBuiltin(asset.guid));
    if (ImGui::Button("o", ImVec2(buttonWidth, 0.0f)))
    {
        m_editor.SelectAsset(asset.guid);
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Show the asset in the Inspector");
    return changed;
}

void InspectorPanel::DrawAsset(const AssetGuid& guid)
{
    assets::AssetDatabase* database = m_editor.GetAssets();
    const std::optional<assets::AssetInfo> info = database ? database->Find(guid) : std::nullopt;
    if (!info)
    {
        ImGui::TextDisabled("The asset %s is not in the project.", guid.ToString().c_str());
        return;
    }
    ImGui::TextUnformatted(info->name.c_str());
    ImGui::TextDisabled("%s", std::string(assets::ToString(info->type)).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("  GUID %s", guid.ToString().c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton("Copy"))
    {
        ImGui::SetClipboardText(guid.ToString().c_str());
    }
    if (!info->file)
    {
        ImGui::TextDisabled("Built into the engine.");
        return;
    }
    const assets::AssetRecord& record = *info->file;
    const bool isSubAsset = info->asset && !info->asset->name.empty();
    ImGui::TextDisabled("Assets/%s", record.path.c_str());
    if (isSubAsset)
    {
        ImGui::TextDisabled("Inside %s.", std::string(record.GetFileName()).c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Show the file"))
        {
            m_editor.SelectAsset(record.guid);
        }
    }
    ImGui::Separator();

    switch (record.status)
    {
    case assets::ImportStatus::Pending:
        ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.4f, 1.0f), "Importing...");
        break;
    case assets::ImportStatus::Imported:
        ImGui::TextDisabled("Imported with %s importer v%u", record.importer.c_str(), record.importerVersion);
        break;
    case assets::ImportStatus::Failed:
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Import failed: %s", record.error.c_str());
        ImGui::PopTextWrapPos();
        break;
    }
    if (!record.warnings.empty())
    {
        ImGui::PushTextWrapPos(0.0f);
        for (const std::string& warning : record.warnings)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.3f, 1.0f), "Warning: %s", warning.c_str());
        }
        ImGui::PopTextWrapPos();
    }

    // Import settings of the file (shared by everything inside it).
    if (m_settingsFor != record.guid || m_settingsVersion != record.version)
    {
        m_settingsFor = record.guid;
        m_settingsVersion = record.version;
        m_settings = database->GetSettings(record.guid);
        m_settingsSaved =
            m_settings ? refl::WriteYaml(refl::SerializeObject(*m_settings.GetType(), m_settings.Get()))
                       : std::string();
    }
    if (m_settings && ImGui::CollapsingHeader("Import Settings", ImGuiTreeNodeFlags_DefaultOpen))
    {
        FieldContext context;
        if (ImGui::BeginTable("importSettings", 2,
                              ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp))
        {
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
            DrawFields(m_settings.GetType()->fields, m_settings.Get(), context, "import");
            ImGui::EndTable();
        }
        const std::string current =
            refl::WriteYaml(refl::SerializeObject(*m_settings.GetType(), m_settings.Get()));
        const bool dirty = current != m_settingsSaved;
        ImGui::BeginDisabled(!dirty);
        if (ImGui::Button("Apply"))
        {
            if (database->SetSettings(record.guid, m_settings))
            {
                m_settingsSaved = current;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Revert"))
        {
            m_settingsVersion = ~u64(0); // read again next frame
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Reimport"))
        {
            database->Reimport(record.guid);
        }
        if (dirty)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("Apply saves the .meta file and imports again.");
        }
    }

    // What the file contains.
    if (!isSubAsset && record.assets.size() > 1 &&
        ImGui::CollapsingHeader("Contents", ImGuiTreeNodeFlags_DefaultOpen))
    {
        for (const AssetBrowserItem& item : ListSubAssets(*database, record.guid))
        {
            ImGui::PushID(item.guid.ToString().c_str());
            const std::string label = std::format("{}  ({})", item.name, assets::ToString(item.type));
            if (ImGui::Selectable(label.c_str()))
            {
                m_editor.SelectAsset(item.guid);
            }
            if (ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload(kAssetPayload, &item.guid, sizeof(AssetGuid));
                ImGui::TextUnformatted(item.name.c_str());
                ImGui::EndDragDropSource();
            }
            ImGui::PopID();
        }
    }
    if (record.status != assets::ImportStatus::Pending &&
        ImGui::CollapsingHeader("Preview", ImGuiTreeNodeFlags_DefaultOpen))
    {
        DrawAssetPreview(guid, info->type);
    }
}

void InspectorPanel::DrawAssetPreview(const AssetGuid& guid, assets::AssetType type)
{
    assets::AssetDatabase* database = m_editor.GetAssets();
    const std::optional<std::vector<u8>> data = database->LoadArtifact(guid);
    if (!data)
    {
        ImGui::TextDisabled("Nothing imported yet.");
        return;
    }
    const auto showTexture = [this](const AssetGuid& textureGuid)
    {
        SceneRenderer* sceneRenderer = m_editor.m_services.sceneRenderer;
        render::Renderer* renderer = m_editor.m_services.renderer;
        if (!sceneRenderer || !renderer)
        {
            return;
        }
        const rhi::TextureHandle texture = sceneRenderer->FindTexture(AssetRef(textureGuid));
        const rhi::TextureDesc* desc = texture ? renderer->GetDevice().GetTextureDesc(texture) : nullptr;
        if (!desc)
        {
            return;
        }
        const f32 width = std::min(ImGui::GetContentRegionAvail().x, 512.0f * ImGui::GetStyle().FontScaleDpi);
        const f32 height =
            width * static_cast<f32>(desc->height) / static_cast<f32>(std::max(desc->width, 1u));
        ImGui::Image(
            ImTextureRef(ImGuiRenderer::ToTextureId(renderer->GetDevice().GetBindlessIndex(texture))),
            ImVec2(width, height));
    };
    switch (type)
    {
    case assets::AssetType::Texture:
        if (const std::optional<assets::TextureData> texture = assets::DecodeTexture(*data))
        {
            usize bytes = texture->pixels.size();
            ImGui::Text("%u x %u, %s, %u mip levels, %.1f KB", texture->width, texture->height,
                        std::string(assets::GetPixelFormatInfo(texture->format).name).c_str(),
                        static_cast<unsigned>(texture->mips.size()), static_cast<f64>(bytes) / 1024.0);
        }
        showTexture(guid);
        break;
    case assets::AssetType::Mesh:
        if (const std::optional<assets::MeshData> mesh = assets::DecodeMesh(*data))
        {
            ImGui::Text("%u vertices, %u triangles", static_cast<unsigned>(mesh->vertices.size()),
                        static_cast<unsigned>(mesh->indices.size() / 3));
            const Vec3 size = mesh->boundsMax - mesh->boundsMin;
            ImGui::Text("Size %.3f x %.3f x %.3f", size.x, size.y, size.z);
        }
        break;
    case assets::AssetType::Material:
        if (const std::optional<assets::MaterialData> material = assets::DecodeMaterial(*data))
        {
            const Vec4 c = material->baseColor;
            ImGui::ColorButton("##color", ImVec4(c.x, c.y, c.z, c.w));
            ImGui::SameLine();
            ImGui::Text("Base colour (linear) %.2f %.2f %.2f %.2f", c.x, c.y, c.z, c.w);
            ImGui::Text("Metallic %.2f, roughness %.2f", material->metallic, material->roughness);
            if (material->baseColorTexture)
            {
                ImGui::Text("Texture: %s", m_editor.GetAssetName(material->baseColorTexture).c_str());
                showTexture(material->baseColorTexture);
            }
        }
        break;
    case assets::AssetType::Model:
        if (const std::optional<assets::ModelData> model = assets::DecodeModel(*data))
        {
            usize parts = 0;
            for (const assets::ModelNode& node : model->nodes)
            {
                parts += node.parts.size();
            }
            ImGui::Text("%u nodes, %u mesh draws", static_cast<unsigned>(model->nodes.size()),
                        static_cast<unsigned>(parts));
            if (ImGui::Button("Place in Scene"))
            {
                m_editor.InstantiateAsset(guid, {}, m_editor.m_sceneView->GetCamera().GetPivot());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("or drag it into the Scene view");
        }
        break;
    case assets::AssetType::Font:
        if (const std::optional<assets::FontData> font = assets::DecodeFont(*data))
        {
            ImGui::Text("%u glyphs at %.0f px, %u kerning pairs", static_cast<unsigned>(font->glyphs.size()),
                        font->pixelSize, static_cast<unsigned>(font->kerning.size()));
            ImGui::TextDisabled(
                "Signed distance field atlas (text drawing arrives with the UI in milestone 9):");
            showTexture(font->atlas);
        }
        break;
    case assets::AssetType::Audio:
        if (const std::optional<assets::AudioData> audio = assets::DecodeAudio(*data))
        {
            ImGui::Text("%s, %u channel%s, %u Hz, %.2f s%s",
                        audio->codec == assets::AudioCodec::Wav   ? "WAV"
                        : audio->codec == assets::AudioCodec::Ogg ? "Ogg Vorbis"
                        : audio->codec == assets::AudioCodec::Mp3 ? "MP3"
                                                                  : "FLAC",
                        audio->channels, audio->channels == 1 ? "" : "s", audio->sampleRate,
                        audio->GetDurationSeconds(), audio->streaming ? ", streamed" : "");
            ImGui::TextDisabled("Playback arrives with the audio system in milestone 7.");
        }
        break;
    case assets::AssetType::Scene:
        if (ImGui::Button("Open Scene"))
        {
            if (const std::optional<assets::AssetInfo> info = database->Find(guid); info && info->file)
            {
                m_editor.RequestOpenScene(database->GetAbsolutePath(info->file->path));
            }
        }
        break;
    case assets::AssetType::Unknown:
        break;
    }
}

} // namespace aether::editor
