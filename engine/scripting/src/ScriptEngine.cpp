#include <aether/core/Log.h>
#include <aether/reflection/DynamicType.h>
#include <aether/reflection/Serialize.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scripting/ScriptEngine.h>

#include "DotNetHost.h"
#include "Interop.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>

namespace aether
{
namespace
{

using namespace scripting;

constexpr std::string_view kLog = "Scripting";
constexpr std::string_view kHostType = "AetherEngine.Interop.Host, AetherEngine.Scripting";
constexpr std::string_view kApiFileName = "AetherEngine.Scripting.dll";

// Component indices of script types, by name, for the whole run: a type that comes back after a reload gets
// its old index, so scenes find their pool again.
std::unordered_map<std::string, u32>& ScriptComponentIndices()
{
    static std::unordered_map<std::string, u32> indices;
    return indices;
}

std::string_view View(const char* text, i32 length)
{
    return text && length > 0 ? std::string_view(text, static_cast<usize>(length)) : std::string_view();
}

struct AssemblyFile
{
    fs::Path path;
    u64 size = 0;
    std::filesystem::file_time_type time;

    friend bool operator==(const AssemblyFile&, const AssemblyFile&) = default;
};

} // namespace

struct ScriptEngine::Impl
{
    struct TypeRecord
    {
        std::string name;
        refl::TypeId id;
        u32 componentIndex = 0;
        std::string assembly;
        refl::TypeInfo layout; // a copy of the registered TypeInfo; `defaults` is laid out by it
        refl::TypeInfo* registered = nullptr;
        refl::TypeInstance defaults; // the C# field initializers' values
    };

    struct Instance
    {
        u64 key = 0;
        Entity entity;
        TypeRecord* type = nullptr;
        void* handle = nullptr; // null when creating the C# object failed (it is not retried)
        u32 stamp = 0;
    };

    ScriptEngineDesc desc;
    bool initialized = false;
    Scene* scene = nullptr;
    bool running = false;
    std::thread::id mainThread;
    ManagedApi managed{};
    NativeApi native{};

    std::vector<std::unique_ptr<TypeRecord>> types;
    std::vector<AssemblyFile> loaded;       // the files the loaded assemblies came from
    std::vector<AssemblyFile> pending;      // a change seen on the last poll, waiting to settle
    std::vector<std::string> assemblyNames; // file names, by assembly index of the current load
    f64 pollTimer = 0.0;
    u32 reloadCount = 0;
    u32 leakedContexts = 0;
    bool loadFailed = false;

    std::vector<Instance> instances;
    std::unordered_map<u64, u32> instanceIndex; // key -> index in instances
    u32 stamp = 0;

    std::function<void()> beforeReload;
    std::function<void()> afterReload;

    static u64 Key(const TypeRecord& type, Entity entity)
    {
        return (static_cast<u64>(type.componentIndex) << 32) | entity.value;
    }

    TypeRecord* FindType(refl::TypeId id)
    {
        for (const auto& type : types)
        {
            if (type->id == id)
            {
                return type.get();
            }
        }
        return nullptr;
    }

    std::vector<AssemblyFile> Scan() const
    {
        std::vector<AssemblyFile> files;
        std::error_code error;
        if (!std::filesystem::is_directory(desc.scriptsDirectory, error))
        {
            return files;
        }
        for (const auto& entry : std::filesystem::directory_iterator(desc.scriptsDirectory, error))
        {
            std::error_code entryError;
            if (!entry.is_regular_file(entryError) || entry.path().extension() != ".dll" ||
                entry.path().filename() == kApiFileName)
            {
                continue;
            }
            AssemblyFile file;
            file.path = entry.path();
            file.size = static_cast<u64>(entry.file_size(entryError));
            file.time = entry.last_write_time(entryError);
            files.push_back(std::move(file));
        }
        std::sort(files.begin(), files.end(),
                  [](const AssemblyFile& a, const AssemblyFile& b) { return a.path < b.path; });
        return files;
    }

    // Instances
    // ----------------------------------------------------------------------------------------------

    void CreateInstance(Entity entity, TypeRecord& type)
    {
        IComponentPool* pool = scene->FindPool(type.id);
        void* data = pool ? pool->GetRaw(entity) : nullptr;
        if (!data)
        {
            return;
        }
        Instance instance;
        instance.key = Key(type, entity);
        instance.entity = entity;
        instance.type = &type;
        instance.stamp = stamp;
        // Registered before the call: OnCreate may add more script components, which land here too.
        instanceIndex[instance.key] = static_cast<u32>(instances.size());
        instances.push_back(instance);
        void* handle = managed.createInstance(type.id.value, entity.value, data);
        const auto it = instanceIndex.find(instance.key);
        if (it != instanceIndex.end())
        {
            instances[it->second].handle = handle;
        }
        else if (handle)
        {
            managed.destroyInstance(handle); // the component went away during OnCreate
        }
    }

    void DestroyInstanceAt(u32 index)
    {
        const Instance instance = instances[index];
        instanceIndex.erase(instance.key);
        if (index + 1 != instances.size())
        {
            instances[index] = instances.back();
            instanceIndex[instances[index].key] = index;
        }
        instances.pop_back();
        if (instance.handle)
        {
            managed.destroyInstance(instance.handle); // OnDestroy, after the bookkeeping is consistent
        }
    }

    void DestroyAllInstances(bool syncFirst)
    {
        if (syncFirst)
        {
            SyncInstances();
        }
        while (!instances.empty())
        {
            DestroyInstanceAt(static_cast<u32>(instances.size() - 1));
        }
        instanceIndex.clear();
    }

    void SyncInstances()
    {
        if (!scene)
        {
            return;
        }
        for (const Instance& instance : instances)
        {
            IComponentPool* pool = scene->FindPool(instance.type->id);
            void* data = pool ? pool->GetRaw(instance.entity) : nullptr;
            if (instance.handle && data)
            {
                managed.syncInstance(instance.handle, data);
            }
        }
    }

    void UpdateInstances(f32 dt)
    {
        ++stamp;
        for (const auto& type : types)
        {
            IComponentPool* pool = scene->FindPool(type->id);
            if (!pool)
            {
                continue;
            }
            // By index: OnCreate may add or remove components of this type.
            for (u32 i = 0; i < pool->Size(); ++i)
            {
                const Entity entity = pool->Entities()[i];
                const auto it = instanceIndex.find(Key(*type, entity));
                if (it != instanceIndex.end())
                {
                    instances[it->second].stamp = stamp;
                }
                else
                {
                    CreateInstance(entity, *type);
                }
            }
        }
        for (u32 i = 0; i < instances.size();)
        {
            if (instances[i].stamp != stamp)
            {
                DestroyInstanceAt(i);
            }
            else
            {
                ++i;
            }
        }
        managed.update(dt);
    }

    // Script components across reloads
    // ------------------------------------------------------------------------

    // Moves every script component of the scene into the object's "unknown components", where the scene
    // keeps (and saves) data of types it does not know, and empties the pools.
    void StashComponents(Scene& target)
    {
        const SceneEntityResolver resolver(target);
        refl::SerializeContext context;
        context.entities = &resolver;
        for (const auto& type : types)
        {
            IComponentPool* pool = target.FindPool(type->id);
            if (!pool || pool->Empty())
            {
                continue;
            }
            for (const Entity entity : pool->Entities())
            {
                refl::DataNode unknown = refl::DataNode::MakeMap();
                if (const refl::DataNode* existing = target.GetUnknownComponents(entity))
                {
                    unknown = *existing;
                }
                unknown.Set(type->name,
                            refl::SerializeObject(pool->GetType(), pool->GetRaw(entity), context));
                target.SetUnknownComponents(entity, std::move(unknown));
            }
            pool->Clear();
        }
    }

    // The reverse: components kept as data whose script type is loaded now become components again.
    void RestoreComponents(Scene& target)
    {
        if (types.empty())
        {
            return;
        }
        std::vector<std::string> warnings;
        const SceneEntityResolver resolver(target);
        refl::SerializeContext context;
        context.entities = &resolver;
        context.warnings = &warnings;
        std::vector<Entity> entities;
        target.ForEachEntity(
            [&](Entity entity)
            {
                if (target.GetUnknownComponents(entity))
                {
                    entities.push_back(entity);
                }
            });
        u32 restored = 0;
        for (const Entity entity : entities)
        {
            const refl::DataNode& unknown = *target.GetUnknownComponents(entity);
            refl::DataNode remaining = refl::DataNode::MakeMap();
            bool changed = false;
            for (usize i = 0; i < unknown.Size(); ++i)
            {
                TypeRecord* type = FindType(refl::TypeId::FromName(unknown.KeyAt(i)));
                if (!type)
                {
                    remaining.Set(unknown.KeyAt(i), unknown.At(i));
                    continue;
                }
                void* component = target.AddComponent(entity, type->id);
                if (component)
                {
                    refl::DeserializeObject(*type->registered, component, unknown.At(i), context);
                    ++restored;
                    changed = true;
                }
            }
            if (changed)
            {
                target.SetUnknownComponents(entity, std::move(remaining));
            }
        }
        // Fields the scripts no longer have are expected after an edit: one line per type, each field once.
        std::vector<std::pair<std::string, std::vector<std::string>>> dropped;
        for (const std::string& warning : warnings)
        {
            const usize marker = warning.find(": unknown field '");
            if (marker == std::string::npos)
            {
                AE_LOG_WARN(kLog, "Script fields: {}", warning);
                continue;
            }
            const std::string type = warning.substr(0, marker);
            const usize start = marker + std::string_view(": unknown field '").size();
            const std::string field = warning.substr(start, warning.find('\'', start) - start);
            auto it = std::find_if(dropped.begin(), dropped.end(),
                                   [&](const auto& entry) { return entry.first == type; });
            if (it == dropped.end())
            {
                dropped.push_back({type, {}});
                it = dropped.end() - 1;
            }
            if (std::find(it->second.begin(), it->second.end(), field) == it->second.end())
            {
                it->second.push_back(field);
            }
        }
        for (const auto& [type, fields] : dropped)
        {
            std::string list;
            for (const std::string& field : fields)
            {
                list += list.empty() ? field : ", " + field;
            }
            AE_LOG_WARN(kLog, "{}: dropped the saved values of fields the script no longer has: {}", type,
                        list);
        }
        if (restored > 0)
        {
            AE_LOG_DEBUG(kLog, "Restored {} script components", restored);
        }
    }

    // Loading and unloading
    // ----------------------------------------------------------------------------------

    void UnloadAssemblies()
    {
        DestroyAllInstances(true);
        if (scene)
        {
            StashComponents(*scene);
        }
        for (const auto& type : types)
        {
            ComponentRegistry::Global().Remove(type->id);
            // The TypeInfo stays registered (pools in scenes point at it) but no longer has defaults.
            type->registered->userData = nullptr;
        }
        types.clear();
        if (!loaded.empty())
        {
            const i32 alive = managed.unloadAssemblies();
            leakedContexts = static_cast<u32>(std::max(alive, 0));
            if (alive > 0)
            {
                AE_LOG_WARN(kLog,
                            "{} script assemblies could not be unloaded from memory yet (something still "
                            "references their types, such as a static field in the engine API or a running "
                            "thread). The new versions load anyway.",
                            alive);
            }
        }
        loaded.clear();
        assemblyNames.clear();
    }

    bool LoadAll(bool force)
    {
        const std::vector<AssemblyFile> files = Scan();
        if (!force && files == loaded && !loadFailed)
        {
            return false;
        }

        // Read everything first: if dotnet build is still writing a file, keep the old version and try again
        // on the next check.
        struct Image
        {
            std::string name;
            std::vector<u8> image;
            std::vector<u8> symbols;
        };
        std::vector<Image> images;
        for (const AssemblyFile& file : files)
        {
            std::optional<std::vector<u8>> bytes = fs::ReadBinary(file.path);
            if (!bytes || bytes->empty())
            {
                AE_LOG_DEBUG(kLog, "'{}' cannot be read yet; trying again later", file.path.string());
                pending.clear();
                return false;
            }
            Image image;
            image.name = file.path.filename().string();
            image.image = std::move(*bytes);
            fs::Path pdb = file.path;
            pdb.replace_extension(".pdb");
            if (std::optional<std::vector<u8>> symbols = fs::ReadBinary(pdb))
            {
                image.symbols = std::move(*symbols);
            }
            images.push_back(std::move(image));
        }

        const bool reloading = !loaded.empty() || reloadCount > 0;
        if (beforeReload)
        {
            beforeReload();
        }
        UnloadAssemblies();

        std::vector<AssemblyImage> blobs;
        for (const Image& image : images)
        {
            AssemblyImage blob{};
            blob.name = image.name.data();
            blob.nameLength = static_cast<i32>(image.name.size());
            blob.image = image.image.data();
            blob.imageLength = static_cast<i64>(image.image.size());
            blob.symbols = image.symbols.empty() ? nullptr : image.symbols.data();
            blob.symbolsLength = static_cast<i64>(image.symbols.size());
            blobs.push_back(blob);
            assemblyNames.push_back(image.name);
        }
        i32 count = 0;
        if (!blobs.empty())
        {
            count = managed.loadAssemblies(blobs.data(), static_cast<i32>(blobs.size()));
        }
        loadFailed = count != static_cast<i32>(blobs.size());
        loaded = files;
        pending.clear();
        if (scene)
        {
            RestoreComponents(*scene);
        }
        if (reloading)
        {
            ++reloadCount;
        }
        if (afterReload)
        {
            afterReload();
        }

        if (blobs.empty())
        {
            AE_LOG_INFO(kLog, "No script assemblies in '{}'", desc.scriptsDirectory.string());
        }
        else
        {
            AE_LOG_INFO(kLog, "{} {} script types from {} of {} assemblies",
                        reloading ? "Reloaded" : "Loaded", types.size(), count, blobs.size());
        }
        return true;
    }

    // Hot reload polling: reload once the folder looked the same on two checks in a row, so a build that is
    // still copying files is not caught halfway.
    void Poll()
    {
        const std::vector<AssemblyFile> files = Scan();
        if (files == loaded && !loadFailed)
        {
            pending.clear();
            return;
        }
        if (files.empty() && loaded.empty())
        {
            return;
        }
        if (pending.empty() || files != pending)
        {
            pending = files;
            return;
        }
        if (files == loaded)
        {
            return; // a failed load of unchanged files: wait for a new build
        }
        LoadAll(true);
    }
};

namespace
{

ScriptEngine::Impl* g_active = nullptr;

bool OnMainThread()
{
    return g_active && std::this_thread::get_id() == g_active->mainThread;
}

// Scene functions refuse calls from other threads and when there is no scene.
Scene* SceneForApi(std::string_view function)
{
    if (!g_active)
    {
        return nullptr;
    }
    if (std::this_thread::get_id() != g_active->mainThread)
    {
        AE_LOG_ERROR(kLog, "{} was called from a worker thread; the scene API is main-thread only", function);
        return nullptr;
    }
    return g_active->scene;
}

Entity ToEntity(u32 value)
{
    return Entity(value);
}

void ApiLog(i32 level, const char* text, i32 length)
{
    const LogLevel logLevel =
        static_cast<LogLevel>(std::clamp<i32>(level, 0, static_cast<i32>(LogLevel::Fatal)));
    log::WriteRaw(logLevel, "Script", View(text, length), std::source_location::current());
}

i32 ApiIsMainThread()
{
    return OnMainThread() ? 1 : 0;
}

std::string* StringOf(void* value, i32 kind)
{
    if (!value)
    {
        return nullptr;
    }
    if (kind != static_cast<i32>(refl::FieldKind::String))
    {
        return nullptr; // asset references are GUIDs, read in place
    }
    return static_cast<std::string*>(value);
}

void ApiStringSet(void* value, i32 kind, const char* text, i32 length)
{
    if (std::string* string = StringOf(value, kind))
    {
        string->assign(View(text, length));
    }
}

i32 ApiStringGet(const void* value, i32 kind, const char** text)
{
    const std::string* string = StringOf(const_cast<void*>(value), kind);
    if (!string)
    {
        *text = nullptr;
        return 0;
    }
    *text = string->data();
    return static_cast<i32>(string->size());
}

const refl::ListOps* ListOpsFor(i32 elementKind, i32 elementSize)
{
    return refl::FindDynamicListOps(static_cast<refl::FieldKind>(elementKind), static_cast<u32>(elementSize));
}

i32 ApiListSize(const void* list, i32 elementKind, i32 elementSize)
{
    const refl::ListOps* ops = ListOpsFor(elementKind, elementSize);
    return ops && list ? static_cast<i32>(ops->size(list)) : 0;
}

void ApiListResize(void* list, i32 elementKind, i32 elementSize, i32 count)
{
    if (const refl::ListOps* ops = ListOpsFor(elementKind, elementSize); ops && list)
    {
        ops->resize(list, static_cast<usize>(std::max(count, 0)));
    }
}

void* ApiListAt(void* list, i32 elementKind, i32 elementSize, i32 index)
{
    const refl::ListOps* ops = ListOpsFor(elementKind, elementSize);
    if (!ops || !list || index < 0 || static_cast<usize>(index) >= ops->size(list))
    {
        return nullptr;
    }
    return ops->at(list, static_cast<usize>(index));
}

i32 ApiRegisterEnum(const ManagedEnumDesc* desc)
{
    refl::EnumInfo info;
    info.name = std::string(View(desc->name, desc->nameLength));
    info.size = static_cast<u32>(desc->size);
    info.isSigned = desc->isSigned != 0;
    for (i32 i = 0; i < desc->count; ++i)
    {
        info.values.push_back(
            {std::string(View(desc->valueNames[i], desc->valueNameLengths[i])), desc->values[i]});
    }
    if (info.name.empty())
    {
        return static_cast<i32>(RegisterStatus::InvalidName);
    }
    refl::TypeRegistry::Global().RegisterEnum(std::move(info));
    return static_cast<i32>(RegisterStatus::Ok);
}

i32 ApiRegisterScriptType(const ManagedTypeDesc* desc, u32* outOffsets, void** outDefaults)
{
    *outDefaults = nullptr;
    for (i32 i = 0; i < desc->fieldCount; ++i)
    {
        outOffsets[i] = ~0u;
    }
    ScriptEngine::Impl* impl = g_active;
    const std::string name(View(desc->name, desc->nameLength));
    if (!impl || name.empty())
    {
        return static_cast<i32>(RegisterStatus::InvalidName);
    }
    refl::TypeRegistry& registry = refl::TypeRegistry::Global();
    const refl::TypeId id = refl::TypeId::FromName(name);
    if (const refl::TypeInfo* existing = registry.Find(id);
        existing && existing->origin == refl::TypeOrigin::Native)
    {
        return static_cast<i32>(RegisterStatus::NameTaken);
    }
    if (impl->FindType(id))
    {
        return static_cast<i32>(RegisterStatus::Duplicate);
    }

    std::vector<refl::DynamicFieldDesc> fields;
    fields.reserve(static_cast<usize>(desc->fieldCount));
    for (i32 i = 0; i < desc->fieldCount; ++i)
    {
        const ManagedFieldDesc& source = desc->fields[i];
        refl::DynamicFieldDesc field;
        field.name = std::string(View(source.name, source.nameLength));
        field.kind = static_cast<refl::FieldKind>(source.kind);
        field.elementKind = static_cast<refl::FieldKind>(source.elementKind);
        field.flags = static_cast<refl::FieldFlags>(source.flags);
        field.rangeMin = source.rangeMin;
        field.rangeMax = source.rangeMax;
        field.tooltip = std::string(View(source.tooltip, source.tooltipLength));
        if (source.enumId != 0)
        {
            field.enumInfo = registry.FindEnum(refl::TypeId{source.enumId});
        }
        fields.push_back(std::move(field));
    }
    std::string skipped;
    refl::TypeInfo info = refl::MakeDynamicType(name, fields, &skipped);
    if (!skipped.empty())
    {
        AE_LOG_WARN(kLog, "{}: these fields have types the engine cannot store and are left out: {}", name,
                    skipped);
    }

    auto record = std::make_unique<ScriptEngine::Impl::TypeRecord>();
    record->name = name;
    record->id = id;
    if (desc->assemblyIndex >= 0 && static_cast<usize>(desc->assemblyIndex) < impl->assemblyNames.size())
    {
        record->assembly = impl->assemblyNames[static_cast<usize>(desc->assemblyIndex)];
    }
    record->layout = info;
    record->layout.id = id;
    record->defaults = refl::TypeInstance(record->layout);
    refl::TypeInfo& registered = registry.Register(std::move(info));
    registered.userData = record->defaults.Get();
    record->registered = &registered;

    auto& indices = ScriptComponentIndices();
    auto [it, inserted] = indices.try_emplace(name, 0u);
    if (inserted)
    {
        it->second = ComponentRegistry::AllocateIndex();
    }
    record->componentIndex = it->second;
    ComponentType component;
    component.info = &registered;
    component.index = record->componentIndex;
    component.createPool = &ComponentRegistry::CreateDynamicPool;
    ComponentRegistry::Global().Add(component);

    for (i32 i = 0; i < desc->fieldCount; ++i)
    {
        if (const refl::FieldInfo* field = registered.FindField(fields[static_cast<usize>(i)].name))
        {
            outOffsets[i] = field->offset;
        }
    }
    *outDefaults = record->defaults.Get();
    impl->types.push_back(std::move(record));
    return static_cast<i32>(RegisterStatus::Ok);
}

u32 ApiEntityCreate(const char* name, i32 length, u32 parent)
{
    Scene* scene = SceneForApi("GameObject.Create");
    if (!scene)
    {
        return 0;
    }
    const std::string_view entityName = length > 0 ? View(name, length) : std::string_view("GameObject");
    const Entity parentEntity = scene->IsAlive(ToEntity(parent)) ? ToEntity(parent) : Entity{};
    return scene->CreateEntity(entityName, parentEntity).value;
}

void ApiEntityDestroy(u32 entity)
{
    if (Scene* scene = SceneForApi("GameObject.Destroy"))
    {
        scene->DestroyEntity(ToEntity(entity));
    }
}

i32 ApiEntityIsAlive(u32 entity)
{
    Scene* scene = SceneForApi("GameObject.IsAlive");
    return scene && scene->IsAlive(ToEntity(entity)) ? 1 : 0;
}

i32 ApiEntityGetName(u32 entity, const char** text)
{
    *text = nullptr;
    Scene* scene = SceneForApi("GameObject.Name");
    if (!scene || !scene->IsAlive(ToEntity(entity)))
    {
        return 0;
    }
    const std::string& name = scene->GetEntityName(ToEntity(entity));
    *text = name.data();
    return static_cast<i32>(name.size());
}

void ApiEntitySetName(u32 entity, const char* name, i32 length)
{
    Scene* scene = SceneForApi("GameObject.Name");
    if (scene && scene->IsAlive(ToEntity(entity)))
    {
        scene->SetEntityName(ToEntity(entity), View(name, length));
    }
}

u32 ApiEntityFind(const char* name, i32 length)
{
    Scene* scene = SceneForApi("GameObject.Find");
    return scene ? scene->FindByName(View(name, length)).value : 0;
}

u32 ApiEntityGetParent(u32 entity)
{
    Scene* scene = SceneForApi("Transform.Parent");
    return scene && scene->IsAlive(ToEntity(entity)) ? scene->GetParent(ToEntity(entity)).value : 0;
}

i32 ApiEntitySetParent(u32 entity, u32 parent, i32 keepWorldTransform)
{
    Scene* scene = SceneForApi("Transform.SetParent");
    if (!scene || !scene->IsAlive(ToEntity(entity)))
    {
        return 0;
    }
    const Entity parentEntity = scene->IsAlive(ToEntity(parent)) ? ToEntity(parent) : Entity{};
    return scene->SetParent(ToEntity(entity), parentEntity, keepWorldTransform != 0) ? 1 : 0;
}

u64 ApiEntityGetStableId(u32 entity)
{
    Scene* scene = SceneForApi("GameObject.Id");
    return scene ? scene->GetId(ToEntity(entity)).value : 0;
}

u32 ApiEntityFindByStableId(u64 id)
{
    Scene* scene = SceneForApi("GameObject.FindById");
    return scene ? scene->FindById(EntityId{id}).value : 0;
}

void* ApiTransformGet(u32 entity)
{
    Scene* scene = SceneForApi("Transform");
    return scene ? scene->TryGet<Transform>(ToEntity(entity)) : nullptr;
}

void ApiTransformGetWorldMatrix(u32 entity, f32* columnMajor16)
{
    Scene* scene = SceneForApi("Transform.WorldMatrix");
    const Mat4 matrix = scene && scene->IsAlive(ToEntity(entity))
                            ? scene->ComputeWorldMatrix(ToEntity(entity))
                            : Mat4::Identity();
    static_assert(sizeof(Mat4) == sizeof(f32) * 16);
    std::memcpy(columnMajor16, &matrix, sizeof(Mat4));
}

void* ApiComponentGet(u32 entity, u64 typeId)
{
    Scene* scene = SceneForApi("GetComponent");
    if (!scene)
    {
        return nullptr;
    }
    IComponentPool* pool = scene->FindPool(refl::TypeId{typeId});
    return pool ? pool->GetRaw(ToEntity(entity)) : nullptr;
}

void* ApiComponentAdd(u32 entity, u64 typeId)
{
    Scene* scene = SceneForApi("AddComponent");
    if (!scene || !scene->IsAlive(ToEntity(entity)))
    {
        return nullptr;
    }
    const refl::TypeId id{typeId};
    IComponentPool* pool = scene->FindPool(id);
    const bool existed = pool && pool->Has(ToEntity(entity));
    void* component = scene->AddComponent(ToEntity(entity), id);
    ScriptEngine::Impl* impl = g_active;
    if (component && !existed && impl->running)
    {
        if (ScriptEngine::Impl::TypeRecord* type = impl->FindType(id))
        {
            impl->CreateInstance(ToEntity(entity), *type);
            component = ApiComponentGet(entity, typeId); // OnCreate may have moved it
        }
    }
    return component;
}

i32 ApiComponentRemove(u32 entity, u64 typeId)
{
    Scene* scene = SceneForApi("RemoveComponent");
    return scene && scene->RemoveComponent(ToEntity(entity), refl::TypeId{typeId}) ? 1 : 0;
}

template<typename T, typename M>
u32 OffsetOf(M T::*member)
{
    static const T prototype{};
    return static_cast<u32>(reinterpret_cast<const u8*>(&(prototype.*member)) -
                            reinterpret_cast<const u8*>(&prototype));
}

NativeApi MakeNativeApi()
{
    NativeApi api{};
    api.size = sizeof(NativeApi);
    api.version = kInteropVersion;
    api.transformPositionOffset = OffsetOf(&Transform::position);
    api.transformRotationOffset = OffsetOf(&Transform::rotation);
    api.transformScaleOffset = OffsetOf(&Transform::scale);
    api.meshRendererMeshOffset = OffsetOf(&MeshRenderer::mesh);
    api.meshRendererBaseColorOffset = OffsetOf(&MeshRenderer::baseColor);
    api.meshRendererMetallicOffset = OffsetOf(&MeshRenderer::metallic);
    api.meshRendererRoughnessOffset = OffsetOf(&MeshRenderer::roughness);
    api.stringSize = static_cast<u32>(sizeof(std::string));
    api.assetRefSize = static_cast<u32>(sizeof(AssetRef));
    api.meshRendererMaterialOffset = OffsetOf(&MeshRenderer::material);
    api.meshRendererTypeId = refl::TypeIdOf<MeshRenderer>().value;
    api.log = &ApiLog;
    api.isMainThread = &ApiIsMainThread;
    api.stringSet = &ApiStringSet;
    api.stringGet = &ApiStringGet;
    api.listSize = &ApiListSize;
    api.listResize = &ApiListResize;
    api.listAt = &ApiListAt;
    api.registerEnum = &ApiRegisterEnum;
    api.registerScriptType = &ApiRegisterScriptType;
    api.entityCreate = &ApiEntityCreate;
    api.entityDestroy = &ApiEntityDestroy;
    api.entityIsAlive = &ApiEntityIsAlive;
    api.entityGetName = &ApiEntityGetName;
    api.entitySetName = &ApiEntitySetName;
    api.entityFind = &ApiEntityFind;
    api.entityGetParent = &ApiEntityGetParent;
    api.entitySetParent = &ApiEntitySetParent;
    api.entityGetStableId = &ApiEntityGetStableId;
    api.entityFindByStableId = &ApiEntityFindByStableId;
    api.transformGet = &ApiTransformGet;
    api.transformGetWorldMatrix = &ApiTransformGetWorldMatrix;
    api.componentGet = &ApiComponentGet;
    api.componentAdd = &ApiComponentAdd;
    api.componentRemove = &ApiComponentRemove;
    return api;
}

// The managed side of the binding layer, fetched once per process (the runtime and the engine API stay).
struct ManagedEntry
{
    bool initialized = false;
    i32 result = -1;
    ManagedApi api{};
    NativeApi native{};
};

ManagedEntry& Entry()
{
    static ManagedEntry entry;
    return entry;
}

} // namespace

ScriptEngine::ScriptEngine()
    : m_impl(std::make_unique<Impl>())
{
}

ScriptEngine::~ScriptEngine()
{
    Shutdown();
}

bool ScriptEngine::Initialize(const ScriptEngineDesc& desc)
{
    if (m_impl->initialized)
    {
        return true;
    }
    if (g_active)
    {
        AE_LOG_ERROR(kLog, "Another ScriptEngine is already running; only one can be active at a time");
        return false;
    }
    Impl& impl = *m_impl;
    impl.desc = desc;
    if (impl.desc.managedDirectory.empty())
    {
        impl.desc.managedDirectory = fs::GetExecutableDirectory() / "managed";
    }
    if (impl.desc.scriptsDirectory.empty())
    {
        impl.desc.scriptsDirectory = fs::GetExecutableDirectory() / "Scripts";
    }
    impl.mainThread = std::this_thread::get_id();

    if (!DotNetHost::Get().Start(impl.desc.managedDirectory))
    {
        return false;
    }
    ManagedEntry& entry = Entry();
    if (!entry.initialized)
    {
        entry.initialized = true;
        const auto initialize =
            reinterpret_cast<InitializeFn>(DotNetHost::Get().GetFunction(kHostType, "Initialize"));
        if (initialize)
        {
            entry.native = MakeNativeApi();
            entry.api.size = 0;
            entry.result = initialize(&entry.native, &entry.api);
            if (entry.result != 0)
            {
                AE_LOG_ERROR(kLog, "The C# engine API did not start (error {}; see the messages above)",
                             entry.result);
            }
            else if (entry.api.size != sizeof(ManagedApi) || entry.api.version != kInteropVersion)
            {
                AE_LOG_ERROR(
                    kLog,
                    "The C# engine API does not match this engine build (binding table {} bytes, "
                    "version {}; expected {} bytes, version {}). Rebuild the AetherScriptingApi target.",
                    entry.api.size, entry.api.version, sizeof(ManagedApi), kInteropVersion);
                entry.result = -2;
            }
        }
    }
    if (entry.result != 0)
    {
        return false;
    }
    impl.managed = entry.api;
    impl.native = entry.native;
    impl.initialized = true;
    g_active = m_impl.get();
    impl.LoadAll(true);
    return true;
}

void ScriptEngine::Shutdown()
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }
    impl.UnloadAssemblies();
    impl.scene = nullptr;
    impl.running = false;
    impl.initialized = false;
    impl.pending.clear();
    if (g_active == m_impl.get())
    {
        g_active = nullptr;
    }
}

bool ScriptEngine::IsInitialized() const
{
    return m_impl->initialized;
}

void ScriptEngine::SetScene(Scene* scene)
{
    Impl& impl = *m_impl;
    if (impl.scene == scene)
    {
        return;
    }
    if (impl.initialized)
    {
        impl.DestroyAllInstances(false);
    }
    impl.scene = scene;
    if (impl.initialized && scene)
    {
        impl.RestoreComponents(*scene); // components loaded before their scripts were
    }
}

Scene* ScriptEngine::GetScene() const
{
    return m_impl->scene;
}

void ScriptEngine::SetRunning(bool running)
{
    Impl& impl = *m_impl;
    if (impl.running == running)
    {
        return;
    }
    if (!running && impl.initialized)
    {
        impl.DestroyAllInstances(false);
    }
    impl.running = running;
}

bool ScriptEngine::IsRunning() const
{
    return m_impl->running;
}

void ScriptEngine::Update(f32 dt)
{
    Impl& impl = *m_impl;
    if (!impl.initialized)
    {
        return;
    }
    if (impl.desc.hotReload)
    {
        impl.pollTimer += dt;
        if (impl.pollTimer >= impl.desc.pollInterval)
        {
            impl.pollTimer = 0.0;
            impl.Poll();
        }
    }
    if (impl.running && impl.scene)
    {
        impl.UpdateInstances(dt);
    }
}

bool ScriptEngine::CheckForChanges()
{
    return m_impl->initialized && m_impl->LoadAll(false);
}

bool ScriptEngine::ReloadAll()
{
    return m_impl->initialized && m_impl->LoadAll(true);
}

void ScriptEngine::SyncInstancesToComponents()
{
    if (m_impl->initialized)
    {
        m_impl->SyncInstances();
    }
}

void ScriptEngine::SetReloadCallbacks(std::function<void()> before, std::function<void()> after)
{
    m_impl->beforeReload = std::move(before);
    m_impl->afterReload = std::move(after);
}

std::vector<ScriptTypeInfo> ScriptEngine::GetScriptTypes() const
{
    std::vector<ScriptTypeInfo> result;
    for (const auto& type : m_impl->types)
    {
        result.push_back({type->name, type->id, type->assembly});
    }
    return result;
}

u32 ScriptEngine::GetAssemblyCount() const
{
    return static_cast<u32>(m_impl->loaded.size());
}

u32 ScriptEngine::GetInstanceCount() const
{
    return static_cast<u32>(m_impl->instances.size());
}

u32 ScriptEngine::GetReloadCount() const
{
    return m_impl->reloadCount;
}

u32 ScriptEngine::GetLeakedLoadContexts() const
{
    return m_impl->leakedContexts;
}

const fs::Path& ScriptEngine::GetScriptsDirectory() const
{
    return m_impl->desc.scriptsDirectory;
}

} // namespace aether
