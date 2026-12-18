#include <aether/reflection/Serialize.h>

#include <charconv>
#include <cstring>
#include <format>
#include <limits>

namespace aether::refl
{
namespace
{

constexpr std::string_view kVersionKey = "_version";

void Warn(const SerializeContext& context, const DataNode& data, std::string_view path, std::string_view what)
{
    if (!context.warnings)
    {
        return;
    }
    if (data.Line() > 0)
    {
        context.warnings->push_back(std::format("line {}: {}: {}", data.Line(), path, what));
    }
    else
    {
        context.warnings->push_back(std::format("{}: {}", path, what));
    }
}

DataNode FloatList(const f32* values, usize count)
{
    DataNode list = DataNode::MakeSequence(true);
    for (usize i = 0; i < count; ++i)
    {
        list.Append(DataNode::MakeScalar(FormatFloat(values[i])));
    }
    return list;
}

bool ReadFloatList(const DataNode& data, f32* values, usize count)
{
    if (!data.IsSequence() || data.Size() != count)
    {
        return false;
    }
    f32 parsed[4] = {};
    for (usize i = 0; i < count; ++i)
    {
        const std::optional<f64> value = data.At(i).AsFloat();
        if (!value)
        {
            return false;
        }
        parsed[i] = static_cast<f32>(*value);
    }
    std::memcpy(values, parsed, count * sizeof(f32));
    return true;
}

usize VectorComponents(FieldKind kind)
{
    switch (kind)
    {
    case FieldKind::Vec2:
        return 2;
    case FieldKind::Vec3:
        return 3;
    case FieldKind::Vec4:
    case FieldKind::Quat:
        return 4;
    default:
        return 0;
    }
}

} // namespace

std::string FormatStableId(u64 id)
{
    return std::format("{:016x}", id);
}

std::optional<u64> ParseStableId(std::string_view text)
{
    if (text.empty() || text.size() > 16)
    {
        return std::nullopt;
    }
    u64 value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (error != std::errc{} || end != text.data() + text.size())
    {
        return std::nullopt;
    }
    return value;
}

DataNode SerializeValue(const ValueType& type, const void* value, const SerializeContext& context)
{
    switch (type.kind)
    {
    case FieldKind::Bool:
        return DataNode::MakeScalar(*static_cast<const bool*>(value) ? "true" : "false");
    case FieldKind::I32:
        return DataNode::MakeScalar(std::to_string(*static_cast<const i32*>(value)));
    case FieldKind::U32:
        return DataNode::MakeScalar(std::to_string(*static_cast<const u32*>(value)));
    case FieldKind::F32:
        return DataNode::MakeScalar(FormatFloat(*static_cast<const f32*>(value)));
    case FieldKind::String:
        return DataNode::MakeString(*static_cast<const std::string*>(value));
    case FieldKind::Vec2:
    case FieldKind::Vec3:
    case FieldKind::Vec4:
    case FieldKind::Quat:
        return FloatList(static_cast<const f32*>(value), VectorComponents(type.kind));
    case FieldKind::Enum:
    {
        const i64 raw = type.enumInfo->Read(value);
        if (const EnumValue* entry = type.enumInfo->FindByValue(raw))
        {
            return DataNode::MakeScalar(entry->name);
        }
        return DataNode::MakeScalar(std::to_string(raw)); // a value without a name: keep the number
    }
    case FieldKind::Asset:
    {
        const AssetRef& asset = *static_cast<const AssetRef*>(value);
        return asset.IsSet() ? DataNode::MakeScalar(asset.guid.ToString()) : DataNode();
    }
    case FieldKind::Entity:
    {
        u32 raw = 0;
        std::memcpy(&raw, value, sizeof(raw));
        const u64 id = (raw != 0 && context.entities) ? context.entities->ToStableId(raw) : 0;
        return id != 0 ? DataNode::MakeScalar(FormatStableId(id)) : DataNode();
    }
    case FieldKind::Struct:
    {
        const TypeInfo* nested = context.Registry().Find(type.structType);
        AE_ASSERT_MSG(nested != nullptr, "A nested struct type is not registered");
        return nested ? SerializeObject(*nested, value, context) : DataNode::MakeMap();
    }
    case FieldKind::List:
        break; // lists are fields: SerializeObject handles them
    }
    return DataNode();
}

DataNode SerializeObject(const TypeInfo& type, const void* object, const SerializeContext& context)
{
    DataNode map = DataNode::MakeMap();
    if (type.version > 1)
    {
        map.Set(kVersionKey, DataNode::MakeScalar(std::to_string(type.version)));
    }
    for (const FieldInfo& field : type.fields)
    {
        if (field.Has(FieldFlags::NoSerialize))
        {
            continue;
        }
        const void* value = field.Get(object);
        if (field.type.kind == FieldKind::List)
        {
            DataNode list = DataNode::MakeSequence();
            const usize count = field.list.size(value);
            for (usize i = 0; i < count; ++i)
            {
                list.Append(SerializeValue(field.element, field.list.atConst(value, i), context));
            }
            map.Set(field.name, std::move(list));
        }
        else
        {
            map.Set(field.name, SerializeValue(field.type, value, context));
        }
    }
    return map;
}

bool DeserializeValue(const ValueType& type, void* value, const DataNode& data,
                      const SerializeContext& context, std::string_view path)
{
    switch (type.kind)
    {
    case FieldKind::Bool:
        if (const std::optional<bool> parsed = data.AsBool())
        {
            *static_cast<bool*>(value) = *parsed;
            return true;
        }
        Warn(context, data, path, "expected true or false");
        return false;
    case FieldKind::I32:
    {
        const std::optional<i64> parsed = data.AsInt();
        if (parsed && *parsed >= std::numeric_limits<i32>::min() &&
            *parsed <= std::numeric_limits<i32>::max())
        {
            *static_cast<i32*>(value) = static_cast<i32>(*parsed);
            return true;
        }
        Warn(context, data, path, "expected a whole number");
        return false;
    }
    case FieldKind::U32:
    {
        const std::optional<i64> parsed = data.AsInt();
        if (parsed && *parsed >= 0 && *parsed <= std::numeric_limits<u32>::max())
        {
            *static_cast<u32*>(value) = static_cast<u32>(*parsed);
            return true;
        }
        Warn(context, data, path, "expected a whole number of 0 or more");
        return false;
    }
    case FieldKind::F32:
        if (const std::optional<f64> parsed = data.AsFloat())
        {
            *static_cast<f32*>(value) = static_cast<f32>(*parsed);
            return true;
        }
        Warn(context, data, path, "expected a number");
        return false;
    case FieldKind::String:
        if (data.IsScalar() || data.IsNull())
        {
            *static_cast<std::string*>(value) = data.Text();
            return true;
        }
        Warn(context, data, path, "expected text");
        return false;
    case FieldKind::Vec2:
    case FieldKind::Vec3:
    case FieldKind::Vec4:
    case FieldKind::Quat:
    {
        const usize count = VectorComponents(type.kind);
        if (ReadFloatList(data, static_cast<f32*>(value), count))
        {
            return true;
        }
        Warn(context, data, path, std::format("expected a list of {} numbers, like [0, 1, 0]", count));
        return false;
    }
    case FieldKind::Enum:
    {
        if (data.IsScalar())
        {
            if (const EnumValue* entry = type.enumInfo->FindByName(data.Text()))
            {
                type.enumInfo->Write(value, entry->value);
                return true;
            }
            if (const std::optional<i64> number = data.AsInt())
            {
                type.enumInfo->Write(value, *number);
                return true;
            }
        }
        std::string names;
        for (const EnumValue& entry : type.enumInfo->values)
        {
            names += names.empty() ? "" : ", ";
            names += entry.name;
        }
        Warn(context, data, path, std::format("expected one of: {}", names));
        return false;
    }
    case FieldKind::Asset:
    {
        auto* asset = static_cast<AssetRef*>(value);
        if (data.IsNull() || (data.IsScalar() && data.Text().empty()))
        {
            *asset = {};
            return true;
        }
        if (data.IsScalar())
        {
            // A GUID, or a built-in asset's name from before milestone 6 ("builtin/Cube").
            if (const std::optional<AssetGuid> guid = AssetGuid::Parse(data.Text()))
            {
                asset->guid = *guid;
                return true;
            }
            if (data.Text().find('/') != std::string_view::npos)
            {
                asset->guid = AssetGuid::FromLegacyId(data.Text()); // a scene file from before milestone 6
                return true;
            }
        }
        Warn(context, data, path, "expected an asset GUID (32 hex digits)");
        return false;
    }
    case FieldKind::Entity:
    {
        u32 raw = 0;
        if (data.IsScalar())
        {
            const std::optional<u64> id = ParseStableId(data.Text());
            if (!id)
            {
                Warn(context, data, path, "expected a game object ID (16 hex digits) or null");
                return false;
            }
            raw = context.entities ? context.entities->FromStableId(*id) : 0;
            if (raw == 0 && *id != 0)
            {
                Warn(context, data, path, std::format("no game object has the ID {}", data.Text()));
            }
        }
        else if (!data.IsNull())
        {
            Warn(context, data, path, "expected a game object ID (16 hex digits) or null");
            return false;
        }
        std::memcpy(value, &raw, sizeof(raw));
        return true;
    }
    case FieldKind::Struct:
    {
        const TypeInfo* nested = context.Registry().Find(type.structType);
        if (!nested)
        {
            Warn(context, data, path, "the struct type is not registered");
            return false;
        }
        if (!data.IsMap())
        {
            Warn(context, data, path, "expected 'key: value' lines");
            return false;
        }
        return DeserializeObject(*nested, value, data, context);
    }
    case FieldKind::List:
        break; // lists are fields: DeserializeObject handles them
    }
    return false;
}

bool DeserializeObject(const TypeInfo& type, void* object, const DataNode& source,
                       const SerializeContext& context)
{
    if (!source.IsMap())
    {
        Warn(context, source, type.name, "expected 'key: value' lines");
        return false;
    }

    // Older data goes through the type's upgrade step first.
    const DataNode* data = &source;
    DataNode upgraded;
    u32 version = 1;
    if (const DataNode* versionNode = source.Find(kVersionKey))
    {
        const std::optional<i64> parsed = versionNode->AsInt();
        if (parsed && *parsed >= 1)
        {
            version = static_cast<u32>(*parsed);
        }
        else
        {
            Warn(context, *versionNode, type.name, "_version must be a whole number of 1 or more");
        }
    }
    if (version > type.version)
    {
        Warn(context, source, type.name,
             std::format("written by a newer version ({} > {}); fields this version doesn't know are skipped",
                         version, type.version));
    }
    else if (version < type.version && type.upgrade)
    {
        upgraded = source;
        upgraded.Remove(kVersionKey);
        type.upgrade(upgraded, version);
        data = &upgraded;
    }

    for (usize i = 0; i < data->Size(); ++i)
    {
        const std::string& key = data->KeyAt(i);
        const DataNode& value = data->At(i);
        if (key == kVersionKey)
        {
            continue;
        }
        const FieldInfo* field = type.FindField(key);
        if (!field || field->Has(FieldFlags::NoSerialize))
        {
            Warn(context, value, type.name, std::format("unknown field '{}' skipped", key));
            continue;
        }
        const std::string path = std::format("{}.{}", type.name, field->name);
        void* target = field->Get(object);
        if (field->type.kind != FieldKind::List)
        {
            DeserializeValue(field->type, target, value, context, path);
            continue;
        }
        if (!value.IsSequence() && !value.IsNull())
        {
            Warn(context, value, path, "expected a list");
            continue;
        }
        field->list.resize(target, value.Size());
        for (usize element = 0; element < value.Size(); ++element)
        {
            DeserializeValue(field->element, field->list.at(target, element), value.At(element), context,
                             std::format("{}[{}]", path, element));
        }
    }
    return true;
}

} // namespace aether::refl
