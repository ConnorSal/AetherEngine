#include <aether/math/Common.h>
#include <aether/reflection/Serialize.h>
#include <aether/scene/SceneSerializer.h>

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
        if (entities.empty())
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
    {
        auto* asset = static_cast<AssetRef*>(value);
        bool changed = false;
        const char* preview = asset->IsSet() ? asset->id.c_str() : "None";
        if (ImGui::BeginCombo(id, preview))
        {
            if (ImGui::Selectable("None", !asset->IsSet()) && asset->IsSet())
            {
                asset->id.clear();
                changed = true;
            }
            std::vector<std::string> known;
            if (m_editor.m_services.sceneRenderer)
            {
                known = m_editor.m_services.sceneRenderer->GetMeshIds();
            }
            else
            {
                known = {"builtin/Cube", "builtin/Plane", "builtin/Sphere"};
            }
            for (const std::string& option : known)
            {
                if (ImGui::Selectable(option.c_str(), option == asset->id) && option != asset->id)
                {
                    asset->id = option;
                    changed = true;
                }
            }
            ImGui::Separator();
            ImGui::TextDisabled("Or type an asset ID:");
            std::string typed = asset->id;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (InputString("##typed", typed, ImGuiInputTextFlags_EnterReturnsTrue))
            {
                asset->id = typed;
                changed = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndCombo();
        }
        return changed;
    }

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

} // namespace aether::editor
