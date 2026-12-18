#pragma once

#include <aether/math/Mat4.h>
#include <aether/platform/FileSystem.h>
#include <aether/platform/Window.h>
#include <aether/render/Mesh.h>
#include <aether/render/RenderGraph.h>
#include <aether/rhi/Device.h>

#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace aether::render
{

using MeshHandle = Handle<struct MeshTag>;

struct Camera
{
    Mat4 view;
    Mat4 projection;
    Vec3 position;

    // Perspective camera at `eye` looking at `target` (+Y up).
    static Camera LookAt(Vec3 eye, Vec3 target, f32 verticalFovRadians, f32 aspect, f32 nearZ = 0.1f,
                         f32 farZ = 1000.0f);
};

// Metallic-roughness material, the same model glTF uses, so imported assets map onto it directly.
struct Material
{
    Vec4 baseColor = {1.0f, 1.0f, 1.0f, 1.0f}; // linear
    f32 metallic = 0.0f;
    f32 roughness = 0.5f;
    rhi::TextureHandle baseColorTexture; // null: white
};

struct DirectionalLight
{
    Vec3 direction = {-0.4f, -1.0f, -0.6f}; // the way the light travels
    Vec3 color = {1.0f, 1.0f, 1.0f};
    f32 intensity = 3.0f;
};

// A textured quad in the sprite camera's space. With the default camera, units are pixels with the origin
// at the bottom-left corner of the window and +Y up, matching the engine's coordinate convention.
struct Sprite
{
    Vec2 position; // centre
    Vec2 size = {64.0f, 64.0f};
    f32 rotation = 0.0f; // radians, counter-clockwise
    Vec4 color = {1.0f, 1.0f, 1.0f, 1.0f};
    Vec4 uvRect = {0.0f, 0.0f, 1.0f, 1.0f}; // min u, min v, max u, max v (for sprite sheets)
    rhi::TextureHandle texture;             // null: white
    i32 layer = 0;                          // higher layers draw on top
};

struct RendererDesc
{
    bool vsync = true;
    bool enableDebugLayer = false;
    bool enableGpuValidation = false;
    bool useWarp = false;
    // Without a window the renderer draws into an offscreen target of this size (tests, thumbnails).
    u32 offscreenWidth = 256;
    u32 offscreenHeight = 256;
    // Folder with the compiled shaders. Empty: <executable folder>/shaders.
    fs::Path shaderDirectory;
    Vec3 clearColor = {0.02f, 0.025f, 0.035f}; // linear HDR
    f32 exposure = 1.0f;
};

// Draws on top of the finished frame, in the back buffer (or the offscreen output), after tonemapping. The
// editor draws its whole user interface this way. The render pass is already begun on the output, with the
// viewport covering it; the output is in R8G8B8A8_UNORM and holds sRGB-encoded colours.
class IRenderOverlay
{
public:
    virtual ~IRenderOverlay() = default;
    virtual void RecordOverlay(RenderPassContext& context, u32 outputWidth, u32 outputHeight) = 0;
};

struct RendererStats
{
    u32 meshDraws = 0;
    u32 sprites = 0;
    u32 passesExecuted = 0;
    u32 transientTextures = 0;
};

// The one render pipeline for 2D and 3D (spec). Each frame builds a render graph:
//   Scene (lit meshes into an HDR target with depth) -> Sprites (into the same HDR target)
//   -> Tonemap (HDR to the back buffer, sRGB encoded).
// Submit draws between frames with DrawMesh and DrawSprite, then call RenderFrame().
class Renderer
{
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // `window` may be null for offscreen rendering.
    bool Initialize(IWindow* window, const RendererDesc& desc);
    void Shutdown();
    bool IsInitialized() const { return m_device != nullptr; }

    // Call on EventType::WindowPixelSizeChanged.
    void Resize(u32 width, u32 height);
    void SetVsync(bool enabled);

    MeshHandle CreateMesh(const MeshData& mesh, std::string_view debugName = {});
    MeshHandle CreateMesh(std::span<const MeshVertex> vertices, std::span<const u32> indices,
                          std::string_view debugName = {});
    void DestroyMesh(MeshHandle mesh);
    // RGBA8 pixels in sRGB, rows tightly packed.
    rhi::TextureHandle CreateTexture(u32 width, u32 height, std::span<const u8> rgba,
                                     std::string_view debugName = {});
    // Any sampled texture, with every mip level's data (block-compressed formats included).
    rhi::TextureHandle CreateTexture(const rhi::TextureDesc& desc,
                                     std::span<const rhi::TextureSubresourceData> mips);
    void DestroyTexture(rhi::TextureHandle texture);

    // A texture the scene can be rendered into (SetViewTarget) and that shaders can then sample, such as the
    // editor's Scene view. R8G8B8A8_UNORM with sRGB-encoded colours, like the back buffer.
    rhi::TextureHandle CreateRenderTarget(u32 width, u32 height, std::string_view debugName = {});
    // Renders the scene (meshes, sprites, tonemap) into `target` instead of the output, from the next
    // RenderFrame() on; null renders into the output again. The output then only gets the overlay. The
    // target is left in the ShaderResource state after each frame.
    void SetViewTarget(rhi::TextureHandle target);
    rhi::TextureHandle GetViewTarget() const { return m_viewTarget; }
    // Size of what the scene is rendered into: the view target, or the output.
    u32 GetViewWidth() const;
    u32 GetViewHeight() const;

    // Draws after the scene each frame (null: none). Not owned.
    void SetOverlay(IRenderOverlay* overlay) { m_overlay = overlay; }

    void SetCamera(const Camera& camera) { m_camera = camera; }
    // Overrides the default pixel-space sprite camera (pixels of the view, origin bottom-left). Reset with
    // ResetSpriteCamera().
    void SetSpriteCamera(const Mat4& viewProjection);
    void ResetSpriteCamera();
    void SetLight(const DirectionalLight& light) { m_light = light; }
    void SetAmbient(Vec3 ambient) { m_ambient = ambient; }
    void SetClearColor(Vec3 color) { m_desc.clearColor = color; }

    void DrawMesh(MeshHandle mesh, const Mat4& world, const Material& material);
    void DrawSprite(const Sprite& sprite);

    // Builds and runs this frame's render graph and presents. Clears the submitted draws.
    void RenderFrame();

    // Copies the last rendered frame of an offscreen renderer into `rgba` (width * height * 4 bytes, top
    // row first). Waits for the GPU. Returns false for window renderers.
    bool ReadbackOutput(std::vector<u8>& rgba);

    u32 GetOutputWidth() const;
    u32 GetOutputHeight() const;
    const RendererStats& GetStats() const { return m_stats; }
    rhi::IDevice& GetDevice() { return *m_device; }

private:
    struct GpuMesh
    {
        rhi::BufferHandle vertices;
        rhi::BufferHandle indices;
        u32 indexCount = 0;
    };

    struct MeshDraw
    {
        MeshHandle mesh;
        Mat4 world;
        Material material;
    };

    bool CreatePipelines();
    void BuildGraph(rhi::TextureHandle output, rhi::ResourceState outputInitial,
                    rhi::ResourceState outputFinal);
    Mat4 GetSpriteViewProjection() const;
    void RecordScene(RenderPassContext& context);
    void RecordSprites(RenderPassContext& context);
    void RecordTonemap(RenderPassContext& context, RGTexture sceneColor);

    RendererDesc m_desc;
    std::unique_ptr<rhi::IDevice> m_device;
    std::unique_ptr<rhi::ISwapChain> m_swapChain;
    std::unique_ptr<TransientTexturePool> m_transientPool;
    RenderGraph m_graph;

    rhi::TextureHandle m_offscreenTarget;
    rhi::TextureHandle m_viewTarget;
    IRenderOverlay* m_overlay = nullptr;
    rhi::BufferHandle m_readbackBuffer;

    rhi::PipelineHandle m_meshPipeline;
    rhi::PipelineHandle m_spritePipeline;
    rhi::PipelineHandle m_tonemapPipeline;
    rhi::TextureHandle m_whiteTexture;

    HandlePool<GpuMesh, MeshTag> m_meshes;
    std::vector<MeshDraw> m_meshDraws;
    std::vector<Sprite> m_sprites;

    Camera m_camera;
    Mat4 m_spriteViewProjection;
    bool m_customSpriteCamera = false;
    DirectionalLight m_light;
    Vec3 m_ambient = {0.08f, 0.09f, 0.11f};
    RendererStats m_stats;
};

} // namespace aether::render
