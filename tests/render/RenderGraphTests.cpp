#include <aether/render/RenderGraph.h>

#include "FakeDevice.h"
#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string_view operands through operator<<

using namespace aether;
using namespace aether::render;
using rhi::LoadOp;
using rhi::ResourceState;

namespace
{

RGTextureDesc ColorDesc(u32 size = 64, rhi::Format format = rhi::Format::R16G16B16A16_FLOAT)
{
    return {size, size, format, {}};
}

RGTextureDesc DepthDesc(u32 size = 64)
{
    return {size, size, rhi::Format::D32_FLOAT, {}};
}

bool HasBarrier(std::span<const RGBarrier> barriers, RGTexture texture, ResourceState before,
                ResourceState after)
{
    for (const RGBarrier& barrier : barriers)
    {
        if (barrier.texture == texture && barrier.before == before && barrier.after == after)
        {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_SUITE("RenderGraph")
{
    TEST_CASE("Passes that feed nothing are culled")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        const RGTexture unused = graph.CreateTexture("Unused", ColorDesc());

        graph.AddPass(
            "Scene", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Orphan", [&](RenderGraphBuilder& b) { b.WriteColor(unused, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Composite",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(output, LoadOp::DontCare);
            },
            [](RenderPassContext&) {});

        REQUIRE(graph.Compile());
        CHECK_FALSE(graph.IsPassCulled(0));
        CHECK(graph.IsPassCulled(1));
        CHECK_FALSE(graph.IsPassCulled(2));
        CHECK(graph.GetPhysicalIndex(unused) == RGTexture::kInvalid);
    }

    TEST_CASE("Side effects keep a pass alive")
    {
        RenderGraph graph;
        const RGTexture scratch = graph.CreateTexture("Scratch", ColorDesc());
        graph.AddPass(
            "Readback",
            [&](RenderGraphBuilder& b)
            {
                b.WriteColor(scratch, LoadOp::Clear);
                b.SetSideEffect();
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());
        CHECK_FALSE(graph.IsPassCulled(0));
    }

    TEST_CASE("A load-write depends on the previous writer")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        graph.AddPass(
            "Opaque", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Sprites", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Load); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Tonemap",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(output);
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());
        CHECK_FALSE(graph.IsPassCulled(0));
        CHECK_FALSE(graph.IsPassCulled(1));
        CHECK_FALSE(graph.IsPassCulled(2));
    }

    TEST_CASE("A clear-write does not keep earlier writers alive")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        graph.AddPass(
            "Overwritten", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Final", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Present",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(output);
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());
        CHECK(graph.IsPassCulled(0));
        CHECK_FALSE(graph.IsPassCulled(1));
    }

    TEST_CASE("Barriers follow each texture through the frame")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        const RGTexture depth = graph.CreateTexture("Depth", DepthDesc());
        graph.AddPass(
            "Scene",
            [&](RenderGraphBuilder& b)
            {
                b.WriteColor(scene, LoadOp::Clear);
                b.WriteDepth(depth, LoadOp::Clear);
            },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Tonemap",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(output, LoadOp::DontCare);
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());

        CHECK(
            HasBarrier(graph.GetPassBarriers(0), scene, ResourceState::Common, ResourceState::RenderTarget));
        CHECK(HasBarrier(graph.GetPassBarriers(0), depth, ResourceState::Common, ResourceState::DepthWrite));
        CHECK(HasBarrier(graph.GetPassBarriers(1), scene, ResourceState::RenderTarget,
                         ResourceState::ShaderResource));
        CHECK(HasBarrier(graph.GetPassBarriers(1), output, ResourceState::Present,
                         ResourceState::RenderTarget));
        CHECK(HasBarrier(graph.GetFinalBarriers(), output, ResourceState::RenderTarget,
                         ResourceState::Present));
        CHECK(graph.GetFinalBarriers().size() == 1);
    }

    TEST_CASE("Usage flags are gathered from every access")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        const RGTexture depth = graph.CreateTexture("Depth", DepthDesc());
        graph.AddPass(
            "Scene",
            [&](RenderGraphBuilder& b)
            {
                b.WriteColor(scene, LoadOp::Clear);
                b.WriteDepth(depth, LoadOp::Clear);
            },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Post",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.ReadDepth(depth);
                b.ReadTexture(depth);
                b.WriteColor(output);
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());
        CHECK(graph.GetTextureUsage(scene) ==
              (rhi::TextureUsage::RenderTarget | rhi::TextureUsage::ShaderResource));
        CHECK(graph.GetTextureUsage(depth) ==
              (rhi::TextureUsage::DepthStencil | rhi::TextureUsage::ShaderResource));
        // Depth that is both tested and sampled stays in DepthRead, which allows both.
        CHECK(
            HasBarrier(graph.GetPassBarriers(1), depth, ResourceState::DepthWrite, ResourceState::DepthRead));
    }

    TEST_CASE("Conflicting uses of one texture in a pass are rejected")
    {
        RenderGraph graph;
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        graph.AddPass(
            "Feedback",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(scene);
                b.SetSideEffect();
            },
            [](RenderPassContext&) {});
        CHECK_FALSE(graph.Compile());
    }

    TEST_CASE("Transients with disjoint lifetimes share a physical texture")
    {
        test::FakeDevice device;
        RenderGraph graph;
        const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture a = graph.CreateTexture("A", ColorDesc());
        const RGTexture b = graph.CreateTexture("B", ColorDesc());
        const RGTexture c = graph.CreateTexture("C", ColorDesc());
        const RGTexture other = graph.CreateTexture("Other", ColorDesc(32));

        graph.AddPass(
            "WriteA", [&](RenderGraphBuilder& builder) { builder.WriteColor(a, LoadOp::Clear); },
            [](RenderPassContext&) {});
        graph.AddPass(
            "AtoB",
            [&](RenderGraphBuilder& builder)
            {
                builder.ReadTexture(a);
                builder.WriteColor(b, LoadOp::Clear);
            },
            [](RenderPassContext&) {});
        graph.AddPass(
            "BtoC",
            [&](RenderGraphBuilder& builder)
            {
                builder.ReadTexture(b);
                builder.WriteColor(c, LoadOp::Clear);
            },
            [](RenderPassContext&) {});
        graph.AddPass(
            "CtoOther",
            [&](RenderGraphBuilder& builder)
            {
                builder.ReadTexture(c);
                builder.WriteColor(other, LoadOp::Clear);
            },
            [](RenderPassContext&) {});
        graph.AddPass(
            "Out",
            [&](RenderGraphBuilder& builder)
            {
                builder.ReadTexture(other);
                builder.WriteColor(output);
            },
            [](RenderPassContext&) {});
        REQUIRE(graph.Compile());

        // B is written in the pass that still reads A, so their lifetimes overlap.
        CHECK(graph.GetPhysicalIndex(a) != graph.GetPhysicalIndex(b));
        // C starts after A's last use, with the same description: it takes A's texture.
        CHECK(graph.GetPhysicalIndex(c) == graph.GetPhysicalIndex(a));
        // A different size never shares.
        CHECK(graph.GetPhysicalIndex(other) != graph.GetPhysicalIndex(a));
        CHECK(graph.GetPhysicalCount() == 3);
    }

    TEST_CASE("Execute binds attachments, runs callbacks and issues barriers")
    {
        test::FakeDevice device;
        TransientTexturePool pool(device);
        RenderGraph graph;
        const rhi::TextureHandle backBuffer = device.MakeExternalTexture();
        const RGTexture output = graph.ImportTexture("Output", backBuffer, ColorDesc(),
                                                     ResourceState::Present, ResourceState::Present);
        const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
        const RGTexture depth = graph.CreateTexture("Depth", DepthDesc());

        int sceneRuns = 0;
        rhi::BindlessIndex sampledIndex = rhi::kInvalidBindlessIndex;
        graph.AddPass(
            "Scene",
            [&](RenderGraphBuilder& b)
            {
                b.WriteColor(scene, LoadOp::Clear);
                b.WriteDepth(depth, LoadOp::Clear);
            },
            [&](RenderPassContext&) { ++sceneRuns; });
        graph.AddPass(
            "Tonemap",
            [&](RenderGraphBuilder& b)
            {
                b.ReadTexture(scene);
                b.WriteColor(output, LoadOp::DontCare);
            },
            [&](RenderPassContext& context) { sampledIndex = context.GetBindlessIndex(scene); });

        REQUIRE(graph.Compile());
        graph.Execute(device, device.commandList, pool);

        CHECK(sceneRuns == 1);
        CHECK(sampledIndex != rhi::kInvalidBindlessIndex);
        CHECK(device.commandList.renderPassDepth == 0);
        REQUIRE(device.commandList.renderPasses.size() == 2);
        const rhi::RenderPassDesc& scenePass = device.commandList.renderPasses[0];
        CHECK(scenePass.colorCount == 1);
        CHECK(scenePass.colors[0].load == LoadOp::Clear);
        CHECK(scenePass.depth.texture.IsValid());
        CHECK(device.commandList.renderPasses[1].colors[0].texture == backBuffer);
        CHECK((device.commandList.events == std::vector<std::string>{"Scene", "Tonemap"}));

        // The back buffer goes to RenderTarget and ends in Present.
        const auto& barriers = device.commandList.barriers;
        REQUIRE_FALSE(barriers.empty());
        CHECK(barriers.back().texture == backBuffer);
        CHECK(barriers.back().state == ResourceState::Present);

        // Scene colour needs RenderTarget | ShaderResource, depth only DepthStencil.
        REQUIRE(device.createdTextures.size() == 2);
        CHECK(pool.GetTextureCount() == 2);
        pool.EndFrame();
    }

    TEST_CASE("The transient pool reuses textures across frames and frees idle ones")
    {
        test::FakeDevice device;
        TransientTexturePool pool(device);
        const RGTextureDesc desc = ColorDesc();
        const auto usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::ShaderResource;

        const rhi::TextureHandle first = pool.Acquire(desc, usage, "A");
        pool.EndFrame();
        const rhi::TextureHandle second = pool.Acquire(desc, usage, "A");
        CHECK(first == second);
        CHECK(device.createdTextures.size() == 1);

        // Two acquires in one frame need two textures.
        const rhi::TextureHandle third = pool.Acquire(desc, usage, "B");
        CHECK(third != second);
        pool.EndFrame();

        for (int frame = 0; frame < 6; ++frame)
        {
            pool.EndFrame(4);
        }
        CHECK(pool.GetTextureCount() == 0);
        CHECK(device.destroyedTextures == 2);
    }

    TEST_CASE("Reset keeps the graph reusable")
    {
        test::FakeDevice device;
        TransientTexturePool pool(device);
        RenderGraph graph;
        for (int frame = 0; frame < 3; ++frame)
        {
            graph.Reset();
            const RGTexture output = graph.ImportTexture("Output", device.MakeExternalTexture(), ColorDesc(),
                                                         ResourceState::Present, ResourceState::Present);
            const RGTexture scene = graph.CreateTexture("Scene", ColorDesc());
            graph.AddPass(
                "Scene", [&](RenderGraphBuilder& b) { b.WriteColor(scene, LoadOp::Clear); },
                [](RenderPassContext&) {});
            graph.AddPass(
                "Out",
                [&](RenderGraphBuilder& b)
                {
                    b.ReadTexture(scene);
                    b.WriteColor(output);
                },
                [](RenderPassContext&) {});
            REQUIRE(graph.Compile());
            graph.Execute(device, device.commandList, pool);
            pool.EndFrame();
            CHECK(graph.GetPassCount() == 2);
            CHECK(graph.GetTextureName(scene) == "Scene");
        }
        // The same physical texture served all three frames.
        CHECK(device.createdTextures.size() == 1);
    }
}
