#pragma once

#include <aether/core/LinearAllocator.h>
#include <aether/rhi/Device.h>

#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace aether::render
{

class RenderGraph;
class TransientTexturePool;

// A texture inside one frame's graph. Only valid for the graph that created it, until Reset().
struct RGTexture
{
    static constexpr u32 kInvalid = 0xFFFFFFFFu;
    u32 index = kInvalid;

    constexpr bool IsValid() const { return index != kInvalid; }
    constexpr explicit operator bool() const { return IsValid(); }
    friend constexpr bool operator==(RGTexture, RGTexture) = default;
};

struct RGTextureDesc
{
    u32 width = 0;
    u32 height = 0;
    rhi::Format format = rhi::Format::R8G8B8A8_UNORM;
    rhi::ClearValue clearValue; // used by LoadOp::Clear

    friend constexpr bool operator==(const RGTextureDesc&, const RGTextureDesc&) = default;
};

enum class RGAccess : u8
{
    ColorWrite, // render target
    DepthWrite, // depth buffer with depth writes
    DepthRead,  // depth buffer, test only
    ShaderRead, // sampled or loaded in a shader
    CopySource,
    CopyDest,
};

// The resource state an access needs.
rhi::ResourceState ToResourceState(RGAccess access);

// A state change the graph inserts before a pass (or at the end, for imported textures).
struct RGBarrier
{
    RGTexture texture;
    rhi::ResourceState before = rhi::ResourceState::Common;
    rhi::ResourceState after = rhi::ResourceState::Common;
};

// Declares what a pass reads and writes. Handed to the setup callback of RenderGraph::AddPass.
class RenderGraphBuilder
{
public:
    // Render target, bound as colour attachment in declaration order.
    void WriteColor(RGTexture texture, rhi::LoadOp load = rhi::LoadOp::Load);
    void WriteDepth(RGTexture texture, rhi::LoadOp load = rhi::LoadOp::Load);
    // Depth test against a depth buffer without writing it (it may be sampled in the same pass).
    void ReadDepth(RGTexture texture);
    void ReadTexture(RGTexture texture);
    void CopyFrom(RGTexture texture);
    void CopyTo(RGTexture texture);
    // Keep the pass even when nothing reads what it writes (readbacks, debug output, GPU timers).
    void SetSideEffect();

private:
    friend class RenderGraph;
    RenderGraphBuilder(RenderGraph& graph, u32 passIndex)
        : m_graph(graph)
        , m_pass(passIndex)
    {
    }

    RenderGraph& m_graph;
    u32 m_pass;
};

// What a pass callback gets when it runs. The graph has already moved its textures into the right state
// and, for passes with attachments, begun the render pass with the viewport covering the first one.
class RenderPassContext
{
public:
    rhi::IDevice& device;
    rhi::ICommandList& cmd;

    rhi::TextureHandle GetTexture(RGTexture texture) const;
    rhi::BindlessIndex GetBindlessIndex(RGTexture texture) const;
    const RGTextureDesc& GetDesc(RGTexture texture) const;

private:
    friend class RenderGraph;
    RenderPassContext(rhi::IDevice& device_, rhi::ICommandList& cmd_, const RenderGraph& graph)
        : device(device_)
        , cmd(cmd_)
        , m_graph(graph)
    {
    }
    const RenderGraph& m_graph;
};

// Frame graph: passes are declared every frame with the textures they read and write. Compile() drops
// passes whose results are never used, works out each transient texture's lifetime and usage, shares one
// physical texture between transients whose lifetimes don't overlap, and computes every state transition.
// Execute() then runs the passes in declaration order with the barriers in place.
//
// Rebuilding the graph each frame does not allocate once the graph's vectors and arena have grown to the
// frame's size: Reset() keeps all capacity.
class RenderGraph
{
public:
    RenderGraph();
    ~RenderGraph();
    RenderGraph(const RenderGraph&) = delete;
    RenderGraph& operator=(const RenderGraph&) = delete;

    // A texture that lives only in this frame. The pool provides the memory at execution.
    RGTexture CreateTexture(std::string_view name, const RGTextureDesc& desc);
    // A texture owned outside the graph (a swap chain back buffer, a persistent target). Writing it keeps a
    // pass alive. `initialState` is its state when the frame starts; it ends the frame in `finalState`.
    RGTexture ImportTexture(std::string_view name, rhi::TextureHandle texture, const RGTextureDesc& desc,
                            rhi::ResourceState initialState, rhi::ResourceState finalState);

    // `setup(RenderGraphBuilder&)` runs now and declares the pass's accesses.
    // `execute(RenderPassContext&)` runs during Execute() if the pass survives culling.
    template<typename SetupFn, typename ExecuteFn>
    void AddPass(std::string_view name, SetupFn&& setup, ExecuteFn&& execute)
    {
        using Callback = std::decay_t<ExecuteFn>;
        const u32 pass = BeginPass(name);
        RenderGraphBuilder builder(*this, pass);
        setup(builder);
        Callback* callback = m_arena.New<Callback>(std::forward<ExecuteFn>(execute));
        auto invoke = [](void* object, RenderPassContext& context)
        { (*static_cast<Callback*>(object))(context); };
        auto destroy = [](void* object) { static_cast<Callback*>(object)->~Callback(); };
        SetPassCallback(pass, callback, invoke,
                        std::is_trivially_destructible_v<Callback> ? nullptr : +destroy);
    }

    // Returns false (and logs) if the graph is invalid, for example a pass that both writes and reads
    // the same texture.
    bool Compile();
    // Runs the compiled graph. Transient textures come from `pool`.
    void Execute(rhi::IDevice& device, rhi::ICommandList& cmd, TransientTexturePool& pool);
    // Forgets all passes and textures, keeping memory for the next frame.
    void Reset();

    // Inspection, for tests and debug views. Valid after Compile().
    u32 GetPassCount() const { return static_cast<u32>(m_passes.size()); }
    std::string_view GetPassName(u32 pass) const;
    bool IsPassCulled(u32 pass) const;
    std::span<const RGBarrier> GetPassBarriers(u32 pass) const;
    std::span<const RGBarrier> GetFinalBarriers() const;
    u32 GetTextureCount() const { return static_cast<u32>(m_textures.size()); }
    std::string_view GetTextureName(RGTexture texture) const;
    const RGTextureDesc& GetTextureDesc(RGTexture texture) const;
    // Union of every usage of a transient texture by the passes that survived culling.
    rhi::TextureUsage GetTextureUsage(RGTexture texture) const;
    // Physical texture a transient shares with others (kInvalid for imported or unused textures).
    u32 GetPhysicalIndex(RGTexture texture) const;
    u32 GetPhysicalCount() const { return static_cast<u32>(m_physical.size()); }

private:
    friend class RenderGraphBuilder;
    friend class RenderPassContext;

    using InvokeFn = void (*)(void*, RenderPassContext&);
    using DestroyFn = void (*)(void*);

    struct Access
    {
        RGTexture texture;
        RGAccess access = RGAccess::ShaderRead;
        rhi::LoadOp load = rhi::LoadOp::Load;
    };

    struct Pass
    {
        std::string_view name;
        u32 firstAccess = 0;
        u32 accessCount = 0;
        u32 firstBarrier = 0;
        u32 barrierCount = 0;
        void* callback = nullptr;
        InvokeFn invoke = nullptr;
        DestroyFn destroy = nullptr;
        bool sideEffect = false;
        bool alive = false;
    };

    struct TextureNode
    {
        std::string_view name;
        RGTextureDesc desc;
        rhi::TextureHandle external;
        rhi::ResourceState initialState = rhi::ResourceState::Common;
        rhi::ResourceState finalState = rhi::ResourceState::Common;
        rhi::TextureUsage usage = rhi::TextureUsage::None;
        u32 firstUse = 0xFFFFFFFFu; // pass index
        u32 lastUse = 0;
        u32 physical = 0xFFFFFFFFu;
        bool imported = false;
    };

    struct Physical
    {
        RGTextureDesc desc;
        rhi::TextureUsage usage = rhi::TextureUsage::None;
        u32 lastUse = 0;
        rhi::TextureHandle texture; // resolved in Execute()
    };

    u32 BeginPass(std::string_view name);
    void SetPassCallback(u32 pass, void* callback, InvokeFn invoke, DestroyFn destroy);
    void AddAccess(u32 pass, RGTexture texture, RGAccess access, rhi::LoadOp load);
    std::string_view CopyName(std::string_view name);
    void DestroyCallbacks();
    void CullPasses();
    bool ValidatePasses();
    void ComputeLifetimes();
    void AssignPhysicalTextures();
    void ComputeBarriers();
    rhi::TextureHandle ResolveTexture(RGTexture texture) const;

    LinearAllocator m_arena;
    std::vector<Pass> m_passes;
    std::vector<Access> m_accesses;
    std::vector<TextureNode> m_textures;
    std::vector<Physical> m_physical;
    std::vector<RGBarrier> m_barriers;
    std::vector<RGBarrier> m_finalBarriers;
    std::vector<u32> m_lastWriter; // scratch for culling
    std::vector<u32> m_stack;      // scratch for culling
    std::vector<std::pair<u32, u32>> m_dependencies;
    std::vector<rhi::ResourceState> m_currentStates; // scratch for barriers
    bool m_compiled = false;
};

// Keeps the physical textures behind transient graph textures alive across frames, so a steady frame
// creates no GPU resources. Textures unused for a few frames are destroyed.
class TransientTexturePool
{
public:
    explicit TransientTexturePool(rhi::IDevice& device);
    ~TransientTexturePool();
    TransientTexturePool(const TransientTexturePool&) = delete;
    TransientTexturePool& operator=(const TransientTexturePool&) = delete;

    rhi::TextureHandle Acquire(const RGTextureDesc& desc, rhi::TextureUsage usage,
                               std::string_view debugName);
    // Returns every texture to the pool and destroys the ones idle for more than `maxIdleFrames` frames.
    void EndFrame(u32 maxIdleFrames = 4);
    void Clear();

    u32 GetTextureCount() const { return static_cast<u32>(m_entries.size()); }

private:
    struct Entry
    {
        RGTextureDesc desc;
        rhi::TextureUsage usage = rhi::TextureUsage::None;
        rhi::TextureHandle texture;
        u32 idleFrames = 0;
        bool inUse = false;
    };

    rhi::IDevice& m_device;
    std::vector<Entry> m_entries;
};

} // namespace aether::render
