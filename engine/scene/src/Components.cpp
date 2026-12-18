#include <aether/reflection/TypeInfo.h>
#include <aether/scene/ComponentRegistry.h>
#include <aether/scene/Components.h>
#include <aether/scene/Entity.h>

#include <atomic>
#include <format>
#include <mutex>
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

const ComponentType* ComponentRegistry::Find(refl::TypeId id) const
{
    const auto it = m_types.find(id);
    return it != m_types.end() ? &it->second : nullptr;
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
                .Field("baseColor", &MeshRenderer::baseColor)
                .Color()
                .Field("metallic", &MeshRenderer::metallic)
                .Range(0.0f, 1.0f)
                .Field("roughness", &MeshRenderer::roughness)
                .Range(0.0f, 1.0f)
                .Field("baseColorTexture", &MeshRenderer::baseColorTexture);

            types.Struct<SpriteRenderer>()
                .Field("texture", &SpriteRenderer::texture)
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
