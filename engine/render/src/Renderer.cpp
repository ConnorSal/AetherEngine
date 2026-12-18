#include <aether/core/Assert.h>
#include <aether/core/Log.h>
#include <aether/render/Renderer.h>

#include <algorithm>
#include <cstring>

namespace aether::render
{
namespace
{

constexpr std::string_view kLogCategory = "Renderer";
constexpr rhi::Format kSceneColorFormat = rhi::Format::R16G16B16A16_FLOAT;
constexpr rhi::Format kDepthFormat = rhi::Format::D32_FLOAT;
constexpr rhi::Format kOutputFormat = rhi::Format::R8G8B8A8_UNORM;

// Mirrors of the HLSL structs in engine/render/shaders. Keep them in sync.
struct DrawConstants
{
    Mat4 world;
    Mat4 normalMatrix;
    Vec4 baseColor;
    f32 metallic;
    f32 roughness;
    u32 vertexBuffer;
    u32 baseColorTexture;
};
static_assert(sizeof(DrawConstants) == 160);

struct ViewConstants
{
    Mat4 viewProjection;
    Vec4 cameraPosition;
    Vec4 lightDirection; // w: intensity
    Vec4 lightColor;
    Vec4 ambient;
};
static_assert(sizeof(ViewConstants) == 128);

struct SpriteInstance
{
    Vec2 position;
    Vec2 size;
    Vec4 uvRect;
    Vec4 color;
    f32 rotation;
    f32 depth;
    u32 texture;
    u32 flags;
};
static_assert(sizeof(SpriteInstance) == 64, "Sprite.hlsl reads 64-byte instances");

struct SpritePush
{
    u32 instanceBuffer;
    u32 instanceOffset;
};

struct TonemapPush
{
    u32 sceneColor;
    f32 exposure;
};

std::vector<u8> LoadShader(const fs::Path& directory, std::string_view name)
{
    const fs::Path path = directory / (std::string(name) + ".cso");
    auto bytes = fs::ReadBinary(path);
    if (!bytes || bytes->empty())
    {
        AE_LOG_ERROR(kLogCategory, "Missing shader {} (was the build's shader step run?)", path.string());
        return {};
    }
    return std::move(*bytes);
}

} // namespace

Camera Camera::LookAt(Vec3 eye, Vec3 target, f32 verticalFovRadians, f32 aspect, f32 nearZ, f32 farZ)
{
    Camera camera;
    camera.view = Mat4::LookAt(eye, target, Vec3::Up());
    camera.projection = Mat4::Perspective(verticalFovRadians, aspect, nearZ, farZ);
    camera.position = eye;
    return camera;
}

Renderer::Renderer() = default;

Renderer::~Renderer()
{
    Shutdown();
}

bool Renderer::Initialize(IWindow* window, const RendererDesc& desc)
{
    m_desc = desc;
    if (m_desc.shaderDirectory.empty())
    {
        m_desc.shaderDirectory = fs::GetExecutableDirectory() / "shaders";
    }

    rhi::DeviceDesc deviceDesc;
    deviceDesc.enableDebugLayer = desc.enableDebugLayer || desc.enableGpuValidation;
    deviceDesc.enableGpuValidation = desc.enableGpuValidation;
    deviceDesc.useWarp = desc.useWarp;
    m_device = rhi::CreateDevice(deviceDesc);
    if (!m_device)
    {
        return false;
    }

    if (window)
    {
        const Extent2D size = window->GetPixelSize();
        rhi::SwapChainDesc swapChainDesc;
        swapChainDesc.nativeWindow = window->GetNativeHandle();
        swapChainDesc.width = size.width;
        swapChainDesc.height = size.height;
        swapChainDesc.format = kOutputFormat;
        swapChainDesc.vsync = desc.vsync;
        m_swapChain = m_device->CreateSwapChain(swapChainDesc);
        if (!m_swapChain)
        {
            Shutdown();
            return false;
        }
    }
    else
    {
        rhi::TextureDesc target;
        target.width = std::max(desc.offscreenWidth, 1u);
        target.height = std::max(desc.offscreenHeight, 1u);
        target.format = kOutputFormat;
        target.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::ShaderResource;
        target.debugName = "Offscreen output";
        m_offscreenTarget = m_device->CreateTexture(target);
        if (!m_offscreenTarget)
        {
            Shutdown();
            return false;
        }
    }

    m_transientPool = std::make_unique<TransientTexturePool>(*m_device);

    const u8 white[4] = {255, 255, 255, 255};
    m_whiteTexture = CreateTexture(1, 1, white, "White");
    if (!m_whiteTexture || !CreatePipelines())
    {
        Shutdown();
        return false;
    }

    ResetSpriteCamera();
    const f32 aspect = static_cast<f32>(GetOutputWidth()) / static_cast<f32>(std::max(GetOutputHeight(), 1u));
    m_camera = Camera::LookAt({0.0f, 1.5f, 4.0f}, Vec3::Zero(), math::ToRadians(60.0f), aspect);

    AE_LOG_INFO(kLogCategory, "Renderer ready on '{}' ({}x{})", m_device->GetInfo().adapterName,
                GetOutputWidth(), GetOutputHeight());
    return true;
}

bool Renderer::CreatePipelines()
{
    const fs::Path& dir = m_desc.shaderDirectory;
    const std::vector<u8> meshVs = LoadShader(dir, "Mesh.vs");
    const std::vector<u8> meshPs = LoadShader(dir, "Mesh.ps");
    const std::vector<u8> spriteVs = LoadShader(dir, "Sprite.vs");
    const std::vector<u8> spritePs = LoadShader(dir, "Sprite.ps");
    const std::vector<u8> tonemapVs = LoadShader(dir, "Tonemap.vs");
    const std::vector<u8> tonemapPs = LoadShader(dir, "Tonemap.ps");
    if (meshVs.empty() || meshPs.empty() || spriteVs.empty() || spritePs.empty() || tonemapVs.empty() ||
        tonemapPs.empty())
    {
        return false;
    }

    rhi::GraphicsPipelineDesc mesh;
    mesh.vertexShader = meshVs;
    mesh.pixelShader = meshPs;
    mesh.colorFormats[0] = kSceneColorFormat;
    mesh.colorCount = 1;
    mesh.depthFormat = kDepthFormat;
    mesh.cull = rhi::CullMode::Back;
    mesh.depth = {true, true, rhi::CompareOp::LessEqual};
    mesh.debugName = "Mesh";
    m_meshPipeline = m_device->CreateGraphicsPipeline(mesh);

    rhi::GraphicsPipelineDesc sprite;
    sprite.vertexShader = spriteVs;
    sprite.pixelShader = spritePs;
    sprite.colorFormats[0] = kSceneColorFormat;
    sprite.colorCount = 1;
    sprite.blend = rhi::BlendMode::AlphaBlend;
    sprite.cull = rhi::CullMode::None; // flipped sprites (negative size) stay visible
    sprite.debugName = "Sprite";
    m_spritePipeline = m_device->CreateGraphicsPipeline(sprite);

    rhi::GraphicsPipelineDesc tonemap;
    tonemap.vertexShader = tonemapVs;
    tonemap.pixelShader = tonemapPs;
    tonemap.colorFormats[0] = kOutputFormat;
    tonemap.colorCount = 1;
    tonemap.cull = rhi::CullMode::None;
    tonemap.debugName = "Tonemap";
    m_tonemapPipeline = m_device->CreateGraphicsPipeline(tonemap);

    return m_meshPipeline && m_spritePipeline && m_tonemapPipeline;
}

void Renderer::Shutdown()
{
    if (!m_device)
    {
        return;
    }
    m_device->WaitIdle();
    m_graph.Reset();
    m_meshDraws.clear();
    m_sprites.clear();
    m_meshes.ForEach(
        [this](MeshHandle, GpuMesh& mesh)
        {
            m_device->Destroy(mesh.vertices);
            m_device->Destroy(mesh.indices);
        });
    m_meshes = {};
    m_transientPool.reset();
    m_swapChain.reset();
    m_overlay = nullptr;
    m_viewTarget = {};
    m_device->Destroy(m_offscreenTarget);
    m_device->Destroy(m_readbackBuffer);
    m_device->Destroy(m_whiteTexture);
    m_device->Destroy(m_meshPipeline);
    m_device->Destroy(m_spritePipeline);
    m_device->Destroy(m_tonemapPipeline);
    m_offscreenTarget = {};
    m_readbackBuffer = {};
    m_whiteTexture = {};
    m_meshPipeline = {};
    m_spritePipeline = {};
    m_tonemapPipeline = {};
    m_device.reset();
}

void Renderer::Resize(u32 width, u32 height)
{
    if (m_swapChain && width > 0 && height > 0)
    {
        m_swapChain->Resize(width, height);
        if (!m_customSpriteCamera)
        {
            ResetSpriteCamera();
        }
    }
}

void Renderer::SetVsync(bool enabled)
{
    m_desc.vsync = enabled;
    if (m_swapChain)
    {
        m_swapChain->SetVsync(enabled);
    }
}

u32 Renderer::GetOutputWidth() const
{
    if (m_swapChain)
    {
        return m_swapChain->GetWidth();
    }
    return m_offscreenTarget ? std::max(m_desc.offscreenWidth, 1u) : 0u;
}

u32 Renderer::GetOutputHeight() const
{
    if (m_swapChain)
    {
        return m_swapChain->GetHeight();
    }
    return m_offscreenTarget ? std::max(m_desc.offscreenHeight, 1u) : 0u;
}

MeshHandle Renderer::CreateMesh(const MeshData& mesh, std::string_view debugName)
{
    return CreateMesh(mesh.vertices, mesh.indices, debugName);
}

MeshHandle Renderer::CreateMesh(std::span<const MeshVertex> meshVertices, std::span<const u32> meshIndices,
                                std::string_view debugName)
{
    if (meshVertices.empty() || meshIndices.empty())
    {
        AE_LOG_ERROR(kLogCategory, "CreateMesh '{}': the mesh is empty", debugName);
        return {};
    }
    GpuMesh gpu;
    rhi::BufferDesc vertices;
    vertices.size = meshVertices.size() * sizeof(MeshVertex);
    vertices.stride = sizeof(MeshVertex);
    vertices.usage = rhi::BufferUsage::ShaderResource;
    vertices.debugName = debugName;
    gpu.vertices = m_device->CreateBuffer(vertices, meshVertices.data());

    rhi::BufferDesc indices;
    indices.size = meshIndices.size() * sizeof(u32);
    indices.usage = rhi::BufferUsage::Index;
    indices.debugName = debugName;
    gpu.indices = m_device->CreateBuffer(indices, meshIndices.data());
    gpu.indexCount = static_cast<u32>(meshIndices.size());

    if (!gpu.vertices || !gpu.indices)
    {
        m_device->Destroy(gpu.vertices);
        m_device->Destroy(gpu.indices);
        return {};
    }
    return m_meshes.Allocate(gpu);
}

void Renderer::DestroyMesh(MeshHandle handle)
{
    if (GpuMesh* mesh = m_meshes.Get(handle))
    {
        m_device->Destroy(mesh->vertices);
        m_device->Destroy(mesh->indices);
        m_meshes.Free(handle);
    }
}

rhi::TextureHandle Renderer::CreateTexture(u32 width, u32 height, std::span<const u8> rgba,
                                           std::string_view debugName)
{
    if (rgba.size() < static_cast<usize>(width) * height * 4u)
    {
        AE_LOG_ERROR(kLogCategory, "CreateTexture '{}': {} bytes is too little for {}x{} RGBA8", debugName,
                     rgba.size(), width, height);
        return {};
    }
    rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = rhi::Format::R8G8B8A8_SRGB;
    desc.usage = rhi::TextureUsage::ShaderResource;
    desc.debugName = debugName;
    return m_device->CreateTexture(desc, rgba.data());
}

rhi::TextureHandle Renderer::CreateTexture(const rhi::TextureDesc& desc,
                                           std::span<const rhi::TextureSubresourceData> mips)
{
    return m_device->CreateTexture(desc, mips);
}

void Renderer::DestroyTexture(rhi::TextureHandle texture)
{
    m_device->Destroy(texture);
}

void Renderer::SetSpriteCamera(const Mat4& viewProjection)
{
    m_spriteViewProjection = viewProjection;
    m_customSpriteCamera = true;
}

void Renderer::ResetSpriteCamera()
{
    m_customSpriteCamera = false;
}

Mat4 Renderer::GetSpriteViewProjection() const
{
    if (m_customSpriteCamera)
    {
        return m_spriteViewProjection;
    }
    return Mat4::Orthographic(0.0f, static_cast<f32>(GetViewWidth()), 0.0f, static_cast<f32>(GetViewHeight()),
                              -1.0f, 1.0f);
}

rhi::TextureHandle Renderer::CreateRenderTarget(u32 width, u32 height, std::string_view debugName)
{
    rhi::TextureDesc desc;
    desc.width = std::max(width, 1u);
    desc.height = std::max(height, 1u);
    desc.format = kOutputFormat;
    desc.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::ShaderResource;
    desc.debugName = debugName;
    return m_device->CreateTexture(desc);
}

void Renderer::SetViewTarget(rhi::TextureHandle target)
{
    m_viewTarget = target;
}

u32 Renderer::GetViewWidth() const
{
    if (m_viewTarget && m_device)
    {
        if (const rhi::TextureDesc* desc = m_device->GetTextureDesc(m_viewTarget))
        {
            return desc->width;
        }
    }
    return GetOutputWidth();
}

u32 Renderer::GetViewHeight() const
{
    if (m_viewTarget && m_device)
    {
        if (const rhi::TextureDesc* desc = m_device->GetTextureDesc(m_viewTarget))
        {
            return desc->height;
        }
    }
    return GetOutputHeight();
}

void Renderer::DrawMesh(MeshHandle mesh, const Mat4& world, const Material& material)
{
    m_meshDraws.push_back({mesh, world, material});
}

void Renderer::DrawSprite(const Sprite& sprite)
{
    m_sprites.push_back(sprite);
}

void Renderer::RenderFrame()
{
    if (!m_device)
    {
        return;
    }
    m_stats = {};
    rhi::ICommandList& cmd = m_device->BeginFrame();

    rhi::TextureHandle output = m_offscreenTarget;
    rhi::ResourceState outputInitial = rhi::ResourceState::ShaderResource;
    rhi::ResourceState outputFinal = rhi::ResourceState::ShaderResource;
    if (m_swapChain)
    {
        output = m_swapChain->GetCurrentBackBuffer();
        outputInitial = rhi::ResourceState::Present;
        outputFinal = rhi::ResourceState::Present;
    }

    m_graph.Reset();
    BuildGraph(output, outputInitial, outputFinal);
    if (m_graph.Compile())
    {
        m_graph.Execute(*m_device, cmd, *m_transientPool);
    }
    for (u32 pass = 0; pass < m_graph.GetPassCount(); ++pass)
    {
        m_stats.passesExecuted += m_graph.IsPassCulled(pass) ? 0u : 1u;
    }
    m_transientPool->EndFrame();
    m_stats.transientTextures = m_transientPool->GetTextureCount();

    m_device->EndFrame(m_swapChain.get());
    m_meshDraws.clear();
    m_sprites.clear();
}

void Renderer::BuildGraph(rhi::TextureHandle output, rhi::ResourceState outputInitial,
                          rhi::ResourceState outputFinal)
{
    RGTextureDesc outputDesc;
    outputDesc.width = GetOutputWidth();
    outputDesc.height = GetOutputHeight();
    outputDesc.format = kOutputFormat;
    outputDesc.clearValue.color = {0.0f, 0.0f, 0.0f, 1.0f};
    const RGTexture backBuffer =
        m_graph.ImportTexture("Output", output, outputDesc, outputInitial, outputFinal);

    // The scene goes into the view target when there is one (the editor's Scene view), else the output.
    const bool hasViewTarget = m_viewTarget && m_device->GetTextureDesc(m_viewTarget) != nullptr;
    RGTexture sceneOutput = backBuffer;
    if (hasViewTarget)
    {
        const rhi::TextureDesc* viewDesc = m_device->GetTextureDesc(m_viewTarget);
        RGTextureDesc targetDesc;
        targetDesc.width = viewDesc->width;
        targetDesc.height = viewDesc->height;
        targetDesc.format = viewDesc->format;
        sceneOutput =
            m_graph.ImportTexture("View", m_viewTarget, targetDesc, rhi::ResourceState::ShaderResource,
                                  rhi::ResourceState::ShaderResource);
    }
    const u32 width = m_graph.GetTextureDesc(sceneOutput).width;
    const u32 height = m_graph.GetTextureDesc(sceneOutput).height;

    RGTextureDesc sceneDesc;
    sceneDesc.width = width;
    sceneDesc.height = height;
    sceneDesc.format = kSceneColorFormat;
    sceneDesc.clearValue.color = Vec4(m_desc.clearColor, 1.0f);
    const RGTexture sceneColor = m_graph.CreateTexture("SceneColor", sceneDesc);

    RGTextureDesc depthDesc;
    depthDesc.width = width;
    depthDesc.height = height;
    depthDesc.format = kDepthFormat;
    depthDesc.clearValue.depth = 1.0f;
    const RGTexture depth = m_graph.CreateTexture("SceneDepth", depthDesc);

    m_graph.AddPass(
        "Scene",
        [&](RenderGraphBuilder& builder)
        {
            builder.WriteColor(sceneColor, rhi::LoadOp::Clear);
            builder.WriteDepth(depth, rhi::LoadOp::Clear);
        },
        [this](RenderPassContext& context) { RecordScene(context); });

    if (!m_sprites.empty())
    {
        m_graph.AddPass(
            "Sprites",
            [&](RenderGraphBuilder& builder) { builder.WriteColor(sceneColor, rhi::LoadOp::Load); },
            [this](RenderPassContext& context) { RecordSprites(context); });
    }

    m_graph.AddPass(
        "Tonemap",
        [&](RenderGraphBuilder& builder)
        {
            builder.ReadTexture(sceneColor);
            builder.WriteColor(sceneOutput, rhi::LoadOp::DontCare);
        },
        [this, sceneColor](RenderPassContext& context) { RecordTonemap(context, sceneColor); });

    if (m_overlay || hasViewTarget)
    {
        m_graph.AddPass(
            "Overlay",
            [&](RenderGraphBuilder& builder)
            {
                if (hasViewTarget)
                {
                    builder.ReadTexture(sceneOutput); // the overlay shows it (the editor's Scene view)
                }
                builder.WriteColor(backBuffer, hasViewTarget ? rhi::LoadOp::Clear : rhi::LoadOp::Load);
            },
            [this, outputDesc](RenderPassContext& context)
            {
                if (m_overlay)
                {
                    m_overlay->RecordOverlay(context, outputDesc.width, outputDesc.height);
                }
            });
    }
}

void Renderer::RecordScene(RenderPassContext& context)
{
    if (m_meshDraws.empty())
    {
        return;
    }
    rhi::ICommandList& cmd = context.cmd;
    cmd.SetPipeline(m_meshPipeline);

    ViewConstants view;
    view.viewProjection = m_camera.projection * m_camera.view;
    view.cameraPosition = Vec4(m_camera.position, 1.0f);
    view.lightDirection = Vec4(Normalize(m_light.direction), m_light.intensity);
    view.lightColor = Vec4(m_light.color, 1.0f);
    view.ambient = Vec4(m_ambient, 0.0f);
    cmd.SetDynamicConstants(1, view);

    for (const MeshDraw& draw : m_meshDraws)
    {
        const GpuMesh* mesh = m_meshes.Get(draw.mesh);
        if (!mesh)
        {
            continue;
        }
        DrawConstants constants;
        constants.world = draw.world;
        constants.normalMatrix = Transpose(Inverse(draw.world));
        constants.baseColor = draw.material.baseColor;
        constants.metallic = draw.material.metallic;
        constants.roughness = draw.material.roughness;
        constants.vertexBuffer = context.device.GetBindlessIndex(mesh->vertices);
        constants.baseColorTexture = draw.material.baseColorTexture
                                         ? context.device.GetBindlessIndex(draw.material.baseColorTexture)
                                         : rhi::kInvalidBindlessIndex;
        cmd.SetDynamicConstants(0, constants);
        cmd.SetIndexBuffer(mesh->indices, rhi::IndexFormat::U32);
        cmd.DrawIndexed(mesh->indexCount);
        ++m_stats.meshDraws;
    }
}

void Renderer::RecordSprites(RenderPassContext& context)
{
    // Lower layers first; stable so equal layers keep submission order.
    std::stable_sort(m_sprites.begin(), m_sprites.end(),
                     [](const Sprite& a, const Sprite& b) { return a.layer < b.layer; });

    const u32 bytes = static_cast<u32>(m_sprites.size() * sizeof(SpriteInstance));
    const rhi::DynamicAllocation allocation = context.cmd.AllocateDynamic(bytes, 16);
    if (!allocation.IsValid())
    {
        return;
    }
    auto* instances = static_cast<SpriteInstance*>(allocation.cpu);
    const rhi::BindlessIndex white = context.device.GetBindlessIndex(m_whiteTexture);
    for (usize i = 0; i < m_sprites.size(); ++i)
    {
        const Sprite& sprite = m_sprites[i];
        SpriteInstance instance;
        instance.position = sprite.position;
        instance.size = sprite.size;
        instance.uvRect = sprite.uvRect;
        instance.color = sprite.color;
        instance.rotation = sprite.rotation;
        instance.depth = 0.0f;
        const rhi::BindlessIndex texture = context.device.GetBindlessIndex(sprite.texture);
        instance.texture = texture != rhi::kInvalidBindlessIndex ? texture : white;
        instance.flags = 0;
        std::memcpy(&instances[i], &instance, sizeof(instance));
    }

    rhi::ICommandList& cmd = context.cmd;
    cmd.SetPipeline(m_spritePipeline);
    cmd.PushConstants(SpritePush{allocation.bufferIndex, allocation.offset});
    cmd.SetDynamicConstants(0, GetSpriteViewProjection());
    cmd.Draw(6, static_cast<u32>(m_sprites.size()));
    m_stats.sprites = static_cast<u32>(m_sprites.size());
}

void Renderer::RecordTonemap(RenderPassContext& context, RGTexture sceneColor)
{
    rhi::ICommandList& cmd = context.cmd;
    cmd.SetPipeline(m_tonemapPipeline);
    cmd.PushConstants(TonemapPush{context.GetBindlessIndex(sceneColor), m_desc.exposure});
    cmd.Draw(3);
}

bool Renderer::ReadbackOutput(std::vector<u8>& rgba)
{
    if (!m_device || !m_offscreenTarget)
    {
        return false;
    }
    const u32 width = GetOutputWidth();
    const u32 height = GetOutputHeight();
    const u32 pitch = rhi::GetTextureCopyRowPitch(kOutputFormat, width);
    if (!m_readbackBuffer)
    {
        rhi::BufferDesc desc;
        desc.size = static_cast<u64>(pitch) * height;
        desc.usage = rhi::BufferUsage::None;
        desc.memory = rhi::MemoryType::Readback;
        desc.debugName = "Output readback";
        m_readbackBuffer = m_device->CreateBuffer(desc);
        if (!m_readbackBuffer)
        {
            return false;
        }
    }

    rhi::ICommandList& cmd = m_device->BeginFrame();
    cmd.TextureBarrier(m_offscreenTarget, rhi::ResourceState::CopySource);
    cmd.CopyTextureToBuffer(m_readbackBuffer, m_offscreenTarget);
    cmd.TextureBarrier(m_offscreenTarget, rhi::ResourceState::ShaderResource);
    m_device->EndFrame(nullptr);
    m_device->WaitIdle();

    const auto* mapped = static_cast<const u8*>(m_device->GetMappedData(m_readbackBuffer));
    rgba.resize(static_cast<usize>(width) * height * 4u);
    for (u32 row = 0; row < height; ++row)
    {
        std::memcpy(rgba.data() + static_cast<usize>(row) * width * 4u,
                    mapped + static_cast<usize>(row) * pitch, static_cast<usize>(width) * 4u);
    }
    return true;
}

} // namespace aether::render
