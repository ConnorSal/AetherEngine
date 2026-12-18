#include <aether/reflection/TypeInfo.h>
#include <aether/scene/ComponentRegistry.h>
#include <aether/scene/Components.h>
#include <aether/scene/Entity.h>

#include <algorithm>
#include <atomic>
#include <format>
#include <mutex>
#include <new>
#include <random>

namespace aether
{

EntityId EntityId::Generate()
{
    // One generator per thread, seeded from the OS. 64 random bits make a clash between two objects created
    // on different machines practically impossible (about 1 in 10^10 for a scene of 100 000 objects).
    thread_local std::mt19937_64 generator(
        []
        {
            std::random_device device;
            return (static_cast<u64>(device()) << 32) ^ static_cast<u64>(device());
        }());
    u64 value = 0;
    while (value == 0)
    {
        value = generator();
    }
    return EntityId{value};
}

std::string EntityId::ToString() const
{
    return std::format("{:016x}", value);
}

namespace detail
{

u32 NextComponentIndex()
{
    static std::atomic<u32> next{0};
    return next.fetch_add(1, std::memory_order_relaxed);
}

} // namespace detail

ComponentRegistry& ComponentRegistry::Global()
{
    static ComponentRegistry registry;
    return registry;
}

const ComponentType& ComponentRegistry::Add(const ComponentType& type)
{
    AE_ASSERT(type.info != nullptr && type.createPool != nullptr);
    ComponentType& slot = m_types[type.info->id];
    slot = type;
    return slot;
}

bool ComponentRegistry::Remove(refl::TypeId id)
{
    return m_types.erase(id) > 0;
}

std::unique_ptr<IComponentPool> ComponentRegistry::CreateDynamicPool(const refl::TypeInfo& info)
{
    return std::make_unique<DynamicComponentPool>(info);
}

const ComponentType* ComponentRegistry::Find(refl::TypeId id) const
{
    const auto it = m_types.find(id);
    return it != m_types.end() ? &it->second : nullptr;
}

// DynamicComponentPool
// ---------------------------------------------------------------------------------------

DynamicComponentPool::~DynamicComponentPool()
{
    Clear();
    Free();
}

void DynamicComponentPool::Free()
{
    if (m_data)
    {
        ::operator delete(m_data, std::align_val_t(m_alignment));
    }
    m_data = nullptr;
    m_capacity = 0;
}

void DynamicComponentPool::Grow()
{
    const refl::TypeInfo& type = GetType();
    if (Empty())
    {
        // Pick up the type's current layout (it may have changed while the pool was empty).
        const u32 alignment = std::max<u32>(type.alignment, 1);
        const u32 stride = (std::max<u32>(type.size, 1) + alignment - 1) / alignment * alignment;
        if (stride != m_stride || alignment != m_alignment)
        {
            Free();
            m_stride = stride;
            m_alignment = alignment;
        }
        if (m_capacity > 0)
        {
            return;
        }
    }
    const u32 capacity = std::max<u32>(m_capacity * 2, 8);
    u8* data = static_cast<u8*>(
        ::operator new(static_cast<usize>(capacity) * m_stride, std::align_val_t(m_alignment)));
    for (u32 i = 0; i < Size(); ++i)
    {
        void* from = m_data + static_cast<usize>(i) * m_stride;
        void* to = data + static_cast<usize>(i) * m_stride;
        type.Construct(to);
        type.Copy(to, from);
        type.Destruct(from);
    }
    if (m_data)
    {
        ::operator delete(m_data, std::align_val_t(m_alignment));
    }
    m_data = data;
    m_capacity = capacity;
}

void* DynamicComponentPool::AddDefault(Entity entity)
{
    if (void* existing = GetRaw(entity))
    {
        return existing;
    }
    if (Empty() || Size() == m_capacity)
    {
        Grow();
    }
    const u32 index = InsertEntity(entity);
    void* component = At(index);
    GetType().Construct(component);
    return component;
}

bool DynamicComponentPool::Remove(Entity entity)
{
    const u32 index = DenseIndex(entity);
    if (index == kNone)
    {
        return false;
    }
    const refl::TypeInfo& type = GetType();
    const u32 last = Size() - 1;
    if (index != last)
    {
        type.Copy(At(index), At(last));
    }
    type.Destruct(At(last));
    EraseEntity(index);
    return true;
}

void* DynamicComponentPool::GetRaw(Entity entity)
{
    const u32 index = DenseIndex(entity);
    return index != kNone ? At(index) : nullptr;
}

void DynamicComponentPool::Clear()
{
    const refl::TypeInfo& type = GetType();
    for (u32 i = 0; i < Size(); ++i)
    {
        type.Destruct(At(i));
    }
    ClearEntities();
}

void RegisterSceneTypes()
{
    static std::once_flag once;
    std::call_once(
        once,
        []
        {
            refl::TypeRegistry& types = refl::TypeRegistry::Global();

            types.Enum<CameraProjection>("CameraProjection")
                .Value("Perspective", CameraProjection::Perspective)
                .Value("Orthographic", CameraProjection::Orthographic);
            types.Enum<LightType>("LightType")
                .Value("Directional", LightType::Directional)
                .Value("Point", LightType::Point)
                .Value("Spot", LightType::Spot);

            types.Struct<Transform>()
                .Field("position", &Transform::position)
                .Field("rotation", &Transform::rotation)
                .Tooltip("Unit quaternion [x, y, z, w]")
                .Field("scale", &Transform::scale);

            types.Struct<Camera>()
                .Field("projection", &Camera::projection)
                .Field("fieldOfView", &Camera::fieldOfView)
                .Range(1.0f, 179.0f)
                .Tooltip("Vertical field of view in degrees")
                .Field("orthographicSize", &Camera::orthographicSize)
                .Tooltip("Half the visible height in world units")
                .Field("nearClip", &Camera::nearClip)
                .Field("farClip", &Camera::farClip)
                .Field("clearColor", &Camera::clearColor)
                .Color()
                .Field("priority", &Camera::priority)
                .Tooltip("The camera with the highest priority renders the scene");

            types.Struct<MeshRenderer>()
                .Field("mesh", &MeshRenderer::mesh)
                .AssetType("Mesh")
                .Field("material", &MeshRenderer::material)
                .AssetType("Material")
                .Tooltip("A material asset. When set, it is used instead of the values below")
                .Field("baseColor", &MeshRenderer::baseColor)
                .Color()
                .Field("metallic", &MeshRenderer::metallic)
                .Range(0.0f, 1.0f)
                .Field("roughness", &MeshRenderer::roughness)
                .Range(0.0f, 1.0f)
                .Field("baseColorTexture", &MeshRenderer::baseColorTexture)
                .AssetType("Texture");

            types.Struct<SpriteRenderer>()
                .Field("texture", &SpriteRenderer::texture)
                .AssetType("Texture")
                .Field("color", &SpriteRenderer::color)
                .Color()
                .Field("size", &SpriteRenderer::size)
                .Field("uvRect", &SpriteRenderer::uvRect)
                .Tooltip("Min u, min v, max u, max v")
                .Field("layer", &SpriteRenderer::layer);

            types.Struct<Light>()
                .Field("type", &Light::type)
                .Field("color", &Light::color)
                .Color()
                .Field("intensity", &Light::intensity)
                .Range(0.0f, 100.0f)
                .Field("range", &Light::range)
                .Field("spotAngle", &Light::spotAngle)
                .Range(1.0f, 179.0f);

            types.Struct<SceneSettings>().Field("ambientLight", &SceneSettings::ambientLight).Color();

            ComponentRegistry& components = ComponentRegistry::Global();
            components.Register<Transform>();
            components.Register<Camera>();
            components.Register<MeshRenderer>();
            components.Register<SpriteRenderer>();
            components.Register<Light>();
        });
}

} // namespace aether
