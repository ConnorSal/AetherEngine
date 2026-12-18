#include <aether/core/Assert.h>
#include <aether/core/Log.h>
#include <aether/render/RenderGraph.h>

#include <cstring>

namespace aether::render
{
namespace
{

constexpr std::string_view kLogCategory = "RenderGraph";
constexpr u32 kNone = 0xFFFFFFFFu;

bool IsWrite(RGAccess access)
{
    return access == RGAccess::ColorWrite || access == RGAccess::DepthWrite || access == RGAccess::CopyDest;
}

rhi::TextureUsage ToUsage(RGAccess access)
{
    switch (access)
    {
    case RGAccess::ColorWrite:
        return rhi::TextureUsage::RenderTarget;
    case RGAccess::DepthWrite:
    case RGAccess::DepthRead:
        return rhi::TextureUsage::DepthStencil;
    case RGAccess::ShaderRead:
        return rhi::TextureUsage::ShaderResource;
    case RGAccess::CopySource:
    case RGAccess::CopyDest:
        return rhi::TextureUsage::None;
    }
    return rhi::TextureUsage::None;
}

} // namespace

rhi::ResourceState ToResourceState(RGAccess access)
{
    switch (access)
    {
    case RGAccess::ColorWrite:
        return rhi::ResourceState::RenderTarget;
    case RGAccess::DepthWrite:
        return rhi::ResourceState::DepthWrite;
    case RGAccess::DepthRead:
        return rhi::ResourceState::DepthRead;
    case RGAccess::ShaderRead:
        return rhi::ResourceState::ShaderResource;
    case RGAccess::CopySource:
        return rhi::ResourceState::CopySource;
    case RGAccess::CopyDest:
        return rhi::ResourceState::CopyDest;
    }
    return rhi::ResourceState::Common;
}

// Builder
// ----------------------------------------------------------------------------------------------------

void RenderGraphBuilder::WriteColor(RGTexture texture, rhi::LoadOp load)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::ColorWrite, load);
}

void RenderGraphBuilder::WriteDepth(RGTexture texture, rhi::LoadOp load)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::DepthWrite, load);
}

void RenderGraphBuilder::ReadDepth(RGTexture texture)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::DepthRead, rhi::LoadOp::Load);
}

void RenderGraphBuilder::ReadTexture(RGTexture texture)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::ShaderRead, rhi::LoadOp::Load);
}

void RenderGraphBuilder::CopyFrom(RGTexture texture)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::CopySource, rhi::LoadOp::Load);
}

void RenderGraphBuilder::CopyTo(RGTexture texture)
{
    m_graph.AddAccess(m_pass, texture, RGAccess::CopyDest, rhi::LoadOp::DontCare);
}

void RenderGraphBuilder::SetSideEffect()
{
    m_graph.m_passes[m_pass].sideEffect = true;
}

// Context
// ------------------------------------------------------------------------------------------------------

rhi::TextureHandle RenderPassContext::GetTexture(RGTexture texture) const
{
    return m_graph.ResolveTexture(texture);
}

rhi::BindlessIndex RenderPassContext::GetBindlessIndex(RGTexture texture) const
{
    return device.GetBindlessIndex(m_graph.ResolveTexture(texture));
}

const RGTextureDesc& RenderPassContext::GetDesc(RGTexture texture) const
{
    return m_graph.GetTextureDesc(texture);
}

// Graph
// ----------------------------------------------------------------------------------------------------------

RenderGraph::RenderGraph()
    : m_arena(16 * 1024)
{
}

RenderGraph::~RenderGraph()
{
    DestroyCallbacks();
}

std::string_view RenderGraph::CopyName(std::string_view name)
{
    if (name.empty())
    {
        return {};
    }
    auto* text = static_cast<char*>(m_arena.Allocate(name.size(), 1));
    std::memcpy(text, name.data(), name.size());
    return {text, name.size()};
}

RGTexture RenderGraph::CreateTexture(std::string_view name, const RGTextureDesc& desc)
{
    AE_ASSERT_MSG(desc.width > 0 && desc.height > 0, "render graph texture '{}' has a zero size", name);
    TextureNode node;
    node.name = CopyName(name);
    node.desc = desc;
    m_textures.push_back(node);
    m_compiled = false;
    return RGTexture{static_cast<u32>(m_textures.size() - 1)};
}

RGTexture RenderGraph::ImportTexture(std::string_view name, rhi::TextureHandle texture,
                                     const RGTextureDesc& desc, rhi::ResourceState initialState,
                                     rhi::ResourceState finalState)
{
    TextureNode node;
    node.name = CopyName(name);
    node.desc = desc;
    node.external = texture;
    node.initialState = initialState;
    node.finalState = finalState;
    node.imported = true;
    m_textures.push_back(node);
    m_compiled = false;
    return RGTexture{static_cast<u32>(m_textures.size() - 1)};
}

u32 RenderGraph::BeginPass(std::string_view name)
{
    Pass pass;
    pass.name = CopyName(name);
    pass.firstAccess = static_cast<u32>(m_accesses.size());
    m_passes.push_back(pass);
    m_compiled = false;
    return static_cast<u32>(m_passes.size() - 1);
}

void RenderGraph::SetPassCallback(u32 pass, void* callback, InvokeFn invoke, DestroyFn destroy)
{
    m_passes[pass].callback = callback;
    m_passes[pass].invoke = invoke;
    m_passes[pass].destroy = destroy;
}

void RenderGraph::AddAccess(u32 pass, RGTexture texture, RGAccess access, rhi::LoadOp load)
{
    AE_ASSERT_MSG(texture.index < m_textures.size(), "pass '{}' uses an invalid texture",
                  m_passes[pass].name);
    AE_ASSERT_MSG(pass == m_passes.size() - 1, "accesses can only be added while the pass is being set up");
    if (texture.index >= m_textures.size())
    {
        return;
    }
    m_accesses.push_back({texture, access, load});
    ++m_passes[pass].accessCount;
}

void RenderGraph::DestroyCallbacks()
{
    for (Pass& pass : m_passes)
    {
        if (pass.destroy)
        {
            pass.destroy(pass.callback);
        }
        pass.destroy = nullptr;
        pass.callback = nullptr;
    }
}

void RenderGraph::Reset()
{
    DestroyCallbacks();
    m_passes.clear();
    m_accesses.clear();
    m_textures.clear();
    m_physical.clear();
    m_barriers.clear();
    m_finalBarriers.clear();
    m_arena.Reset();
    m_compiled = false;
}

bool RenderGraph::ValidatePasses()
{
    bool valid = true;
    for (const Pass& pass : m_passes)
    {
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& a = m_accesses[pass.firstAccess + i];
            for (u32 j = i + 1; j < pass.accessCount; ++j)
            {
                const Access& b = m_accesses[pass.firstAccess + j];
                if (a.texture != b.texture)
                {
                    continue;
                }
                // Depth test plus sampling of the same depth buffer is the one legal combination.
                const bool depthReadAndSample =
                    (a.access == RGAccess::DepthRead && b.access == RGAccess::ShaderRead) ||
                    (a.access == RGAccess::ShaderRead && b.access == RGAccess::DepthRead);
                if (!depthReadAndSample && a.access != b.access)
                {
                    AE_LOG_ERROR(kLogCategory, "Pass '{}' uses texture '{}' in two conflicting ways",
                                 pass.name, m_textures[a.texture.index].name);
                    valid = false;
                }
            }
        }
    }
    return valid;
}

void RenderGraph::CullPasses()
{
    // Every read (and every write that loads previous contents) depends on the last pass that wrote the
    // texture before it. Passes reachable from a root (side effect or imported output) survive.
    m_lastWriter.assign(m_textures.size(), kNone);
    m_dependencies.clear();
    m_stack.clear();

    for (u32 p = 0; p < m_passes.size(); ++p)
    {
        Pass& pass = m_passes[p];
        pass.alive = false;
        bool isRoot = pass.sideEffect;
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& access = m_accesses[pass.firstAccess + i];
            const bool loadsPrevious = !IsWrite(access.access) || access.load == rhi::LoadOp::Load;
            const u32 writer = m_lastWriter[access.texture.index];
            if (loadsPrevious && writer != kNone && writer != p)
            {
                m_dependencies.emplace_back(p, writer);
            }
        }
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& access = m_accesses[pass.firstAccess + i];
            if (IsWrite(access.access))
            {
                m_lastWriter[access.texture.index] = p;
                if (m_textures[access.texture.index].imported)
                {
                    isRoot = true;
                }
            }
        }
        if (isRoot)
        {
            pass.alive = true;
            m_stack.push_back(p);
        }
    }

    while (!m_stack.empty())
    {
        const u32 p = m_stack.back();
        m_stack.pop_back();
        for (const auto& [from, to] : m_dependencies)
        {
            if (from == p && !m_passes[to].alive)
            {
                m_passes[to].alive = true;
                m_stack.push_back(to);
            }
        }
    }
}

void RenderGraph::ComputeLifetimes()
{
    for (TextureNode& texture : m_textures)
    {
        texture.firstUse = kNone;
        texture.lastUse = 0;
        texture.usage = rhi::TextureUsage::None;
        texture.physical = kNone;
    }
    for (u32 p = 0; p < m_passes.size(); ++p)
    {
        const Pass& pass = m_passes[p];
        if (!pass.alive)
        {
            continue;
        }
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& access = m_accesses[pass.firstAccess + i];
            TextureNode& texture = m_textures[access.texture.index];
            if (texture.firstUse == kNone)
            {
                texture.firstUse = p;
                if (!texture.imported && (!IsWrite(access.access) || access.load == rhi::LoadOp::Load))
                {
                    AE_LOG_WARN(kLogCategory,
                                "Pass '{}' reads transient texture '{}' before anything writes it", pass.name,
                                texture.name);
                }
            }
            texture.lastUse = p;
            texture.usage |= ToUsage(access.access);
        }
    }
}

void RenderGraph::AssignPhysicalTextures()
{
    // Greedy: walk transients in order of first use and reuse a physical texture with the same description
    // whose last user ran before this texture's first.
    m_physical.clear();
    for (u32 p = 0; p < m_passes.size(); ++p)
    {
        for (TextureNode& texture : m_textures)
        {
            if (texture.imported || texture.firstUse != p)
            {
                continue;
            }
            for (u32 i = 0; i < m_physical.size(); ++i)
            {
                Physical& physical = m_physical[i];
                if (physical.lastUse < texture.firstUse && physical.desc == texture.desc &&
                    physical.usage == texture.usage)
                {
                    texture.physical = i;
                    physical.lastUse = texture.lastUse;
                    break;
                }
            }
            if (texture.physical == kNone)
            {
                texture.physical = static_cast<u32>(m_physical.size());
                m_physical.push_back({texture.desc, texture.usage, texture.lastUse, {}});
            }
        }
    }
}

void RenderGraph::ComputeBarriers()
{
    m_barriers.clear();
    m_finalBarriers.clear();
    m_currentStates.resize(m_textures.size());
    for (u32 t = 0; t < m_textures.size(); ++t)
    {
        m_currentStates[t] = m_textures[t].initialState;
    }

    for (Pass& pass : m_passes)
    {
        pass.firstBarrier = static_cast<u32>(m_barriers.size());
        pass.barrierCount = 0;
        if (!pass.alive)
        {
            continue;
        }
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& access = m_accesses[pass.firstAccess + i];
            rhi::ResourceState required = ToResourceState(access.access);
            if (access.access == RGAccess::ShaderRead)
            {
                // A depth buffer that is also depth-tested in this pass stays in DepthRead, which allows
                // sampling.
                for (u32 j = 0; j < pass.accessCount; ++j)
                {
                    const Access& other = m_accesses[pass.firstAccess + j];
                    if (other.texture == access.texture && other.access == RGAccess::DepthRead)
                    {
                        required = rhi::ResourceState::DepthRead;
                    }
                }
            }
            rhi::ResourceState& current = m_currentStates[access.texture.index];
            if (current != required)
            {
                m_barriers.push_back({access.texture, current, required});
                ++pass.barrierCount;
                current = required;
            }
        }
    }

    for (u32 t = 0; t < m_textures.size(); ++t)
    {
        const TextureNode& texture = m_textures[t];
        if (texture.imported && m_currentStates[t] != texture.finalState)
        {
            m_finalBarriers.push_back({RGTexture{t}, m_currentStates[t], texture.finalState});
        }
    }
}

bool RenderGraph::Compile()
{
    if (!ValidatePasses())
    {
        return false;
    }
    CullPasses();
    ComputeLifetimes();
    AssignPhysicalTextures();
    ComputeBarriers();
    m_compiled = true;
    return true;
}

rhi::TextureHandle RenderGraph::ResolveTexture(RGTexture texture) const
{
    if (texture.index >= m_textures.size())
    {
        return {};
    }
    const TextureNode& node = m_textures[texture.index];
    if (node.imported)
    {
        return node.external;
    }
    return node.physical < m_physical.size() ? m_physical[node.physical].texture : rhi::TextureHandle{};
}

void RenderGraph::Execute(rhi::IDevice& device, rhi::ICommandList& cmd, TransientTexturePool& pool)
{
    if (!m_compiled && !Compile())
    {
        return;
    }

    for (u32 i = 0; i < m_physical.size(); ++i)
    {
        Physical& physical = m_physical[i];
        // Name the physical texture after the first graph texture that uses it.
        std::string_view name;
        for (const TextureNode& texture : m_textures)
        {
            if (texture.physical == i)
            {
                name = texture.name;
                break;
            }
        }
        physical.texture = pool.Acquire(physical.desc, physical.usage, name);
    }

    RenderPassContext context(device, cmd, *this);
    for (const Pass& pass : m_passes)
    {
        if (!pass.alive)
        {
            continue;
        }
        cmd.BeginEvent(pass.name);
        for (u32 i = 0; i < pass.barrierCount; ++i)
        {
            const RGBarrier& barrier = m_barriers[pass.firstBarrier + i];
            cmd.TextureBarrier(ResolveTexture(barrier.texture), barrier.after);
        }

        rhi::RenderPassDesc renderPass;
        bool hasAttachments = false;
        for (u32 i = 0; i < pass.accessCount; ++i)
        {
            const Access& access = m_accesses[pass.firstAccess + i];
            const TextureNode& texture = m_textures[access.texture.index];
            if (access.access == RGAccess::ColorWrite && renderPass.colorCount < rhi::kMaxColorAttachments)
            {
                rhi::ColorAttachment& color = renderPass.colors[renderPass.colorCount++];
                color.texture = ResolveTexture(access.texture);
                color.load = access.load;
                color.clearColor = texture.desc.clearValue.color;
                hasAttachments = true;
            }
            else if (access.access == RGAccess::DepthWrite || access.access == RGAccess::DepthRead)
            {
                renderPass.depth.texture = ResolveTexture(access.texture);
                renderPass.depth.load = access.load;
                renderPass.depth.clearDepth = texture.desc.clearValue.depth;
                renderPass.depth.readOnly = access.access == RGAccess::DepthRead;
                hasAttachments = true;
            }
        }

        if (hasAttachments)
        {
            cmd.BeginRenderPass(renderPass);
        }
        else
        {
            cmd.FlushBarriers();
        }
        if (pass.invoke)
        {
            pass.invoke(pass.callback, context);
        }
        if (hasAttachments)
        {
            cmd.EndRenderPass();
        }
        cmd.EndEvent();
    }

    for (const RGBarrier& barrier : m_finalBarriers)
    {
        cmd.TextureBarrier(ResolveTexture(barrier.texture), barrier.after);
    }
    cmd.FlushBarriers();
}

// Inspection ------------------------------------------------------------------------------------------------

std::string_view RenderGraph::GetPassName(u32 pass) const
{
    return pass < m_passes.size() ? m_passes[pass].name : std::string_view{};
}

bool RenderGraph::IsPassCulled(u32 pass) const
{
    return pass >= m_passes.size() || !m_passes[pass].alive;
}

std::span<const RGBarrier> RenderGraph::GetPassBarriers(u32 pass) const
{
    if (pass >= m_passes.size())
    {
        return {};
    }
    return std::span<const RGBarrier>(m_barriers)
        .subspan(m_passes[pass].firstBarrier, m_passes[pass].barrierCount);
}

std::span<const RGBarrier> RenderGraph::GetFinalBarriers() const
{
    return m_finalBarriers;
}

std::string_view RenderGraph::GetTextureName(RGTexture texture) const
{
    return texture.index < m_textures.size() ? m_textures[texture.index].name : std::string_view{};
}

const RGTextureDesc& RenderGraph::GetTextureDesc(RGTexture texture) const
{
    AE_ASSERT(texture.index < m_textures.size());
    return m_textures[texture.index].desc;
}

rhi::TextureUsage RenderGraph::GetTextureUsage(RGTexture texture) const
{
    return texture.index < m_textures.size() ? m_textures[texture.index].usage : rhi::TextureUsage::None;
}

u32 RenderGraph::GetPhysicalIndex(RGTexture texture) const
{
    return texture.index < m_textures.size() ? m_textures[texture.index].physical : kNone;
}

// Pool
// --------------------------------------------------------------------------------------------------------

TransientTexturePool::TransientTexturePool(rhi::IDevice& device)
    : m_device(device)
{
}

TransientTexturePool::~TransientTexturePool()
{
    Clear();
}

rhi::TextureHandle TransientTexturePool::Acquire(const RGTextureDesc& desc, rhi::TextureUsage usage,
                                                 std::string_view debugName)
{
    for (Entry& entry : m_entries)
    {
        if (!entry.inUse && entry.desc == desc && entry.usage == usage)
        {
            entry.inUse = true;
            entry.idleFrames = 0;
            return entry.texture;
        }
    }

    rhi::TextureDesc textureDesc;
    textureDesc.width = desc.width;
    textureDesc.height = desc.height;
    textureDesc.format = desc.format;
    textureDesc.usage = usage == rhi::TextureUsage::None ? rhi::TextureUsage::ShaderResource : usage;
    textureDesc.clearValue = desc.clearValue;
    textureDesc.debugName = debugName;
    Entry entry;
    entry.desc = desc;
    entry.usage = usage;
    entry.texture = m_device.CreateTexture(textureDesc);
    entry.inUse = true;
    AE_LOG_DEBUG(kLogCategory, "Created transient texture '{}' {}x{} {}", debugName, desc.width, desc.height,
                 rhi::GetFormatInfo(desc.format).name);
    m_entries.push_back(entry);
    return entry.texture;
}

void TransientTexturePool::EndFrame(u32 maxIdleFrames)
{
    usize kept = 0;
    for (usize i = 0; i < m_entries.size(); ++i)
    {
        Entry& entry = m_entries[i];
        if (!entry.inUse && ++entry.idleFrames > maxIdleFrames)
        {
            m_device.Destroy(entry.texture);
            continue;
        }
        entry.inUse = false;
        m_entries[kept++] = entry;
    }
    m_entries.resize(kept);
}

void TransientTexturePool::Clear()
{
    for (const Entry& entry : m_entries)
    {
        m_device.Destroy(entry.texture);
    }
    m_entries.clear();
}

} // namespace aether::render
