#include <aether/core/Assert.h>

#include "D3D12Device.h"

#include <algorithm>
#include <cstring>

namespace aether::rhi::d3d12
{

D3D12CommandList::D3D12CommandList(D3D12Device& device)
    : m_device(device)
{
    m_pendingBarriers.reserve(32);
}

bool D3D12CommandList::Initialize()
{
    // Created closed against a throwaway allocator state; Begin() resets it every frame.
    ComPtr<ID3D12CommandAllocator> allocator;
    if (!CheckHr(m_device.GetNative()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                              IID_PPV_ARGS(&allocator)),
                 "CreateCommandAllocator") ||
        !CheckHr(m_device.GetNative()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                                         nullptr, IID_PPV_ARGS(&m_list)),
                 "CreateCommandList"))
    {
        return false;
    }
    m_list->Close();
    SetDebugName(m_list.Get(), "Frame command list");
    return true;
}

void D3D12CommandList::Begin(ID3D12CommandAllocator* allocator)
{
    m_list->Reset(allocator, nullptr);
    ID3D12DescriptorHeap* heaps[] = {m_device.GetResourceHeap().GetHeap()};
    m_list->SetDescriptorHeaps(1, heaps);
    m_list->SetGraphicsRootSignature(m_device.GetRootSignature());
    m_pendingBarriers.clear();
    m_inRenderPass = false;
}

void D3D12CommandList::Close()
{
    AE_ASSERT_MSG(!m_inRenderPass, "frame ended inside a render pass");
    FlushBarriers();
    m_list->Close();
}

void D3D12CommandList::TextureBarrier(TextureHandle handle, ResourceState state)
{
    TextureResource* texture = m_device.GetTexture(handle);
    AE_ASSERT_MSG(texture, "TextureBarrier on an invalid texture");
    if (!texture || texture->state == state)
    {
        return;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = texture->resource.Get();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = ToD3D12State(texture->state);
    barrier.Transition.StateAfter = ToD3D12State(state);
    m_pendingBarriers.push_back(barrier);
    texture->state = state;
}

void D3D12CommandList::FlushBarriers()
{
    if (!m_pendingBarriers.empty())
    {
        m_list->ResourceBarrier(static_cast<UINT>(m_pendingBarriers.size()), m_pendingBarriers.data());
        m_pendingBarriers.clear();
    }
}

void D3D12CommandList::BeginRenderPass(const RenderPassDesc& desc)
{
    AE_ASSERT_MSG(!m_inRenderPass, "BeginRenderPass inside another render pass");
    FlushBarriers();

    D3D12_CPU_DESCRIPTOR_HANDLE rtvs[kMaxColorAttachments]{};
    u32 width = 0;
    u32 height = 0;
    const u32 colorCount = std::min(desc.colorCount, kMaxColorAttachments);
    for (u32 i = 0; i < colorCount; ++i)
    {
        const ColorAttachment& attachment = desc.colors[i];
        TextureResource* texture = m_device.GetTexture(attachment.texture);
        AE_ASSERT_MSG(texture && texture->rtv != kInvalidDescriptor,
                      "color attachment {} is not a render target", i);
        if (!texture)
        {
            return;
        }
        AE_ASSERT_MSG(texture->state == ResourceState::RenderTarget, "color attachment {} is in state {}", i,
                      ToString(texture->state));
        rtvs[i] = m_device.GetRtvHeap().GetCpu(texture->rtv);
        if (attachment.load == LoadOp::Clear)
        {
            const f32 color[4] = {attachment.clearColor.x, attachment.clearColor.y, attachment.clearColor.z,
                                  attachment.clearColor.w};
            m_list->ClearRenderTargetView(rtvs[i], color, 0, nullptr);
        }
        if (i == 0)
        {
            width = texture->desc.width;
            height = texture->desc.height;
        }
    }

    D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
    const D3D12_CPU_DESCRIPTOR_HANDLE* dsvPtr = nullptr;
    if (desc.depth.texture)
    {
        TextureResource* texture = m_device.GetTexture(desc.depth.texture);
        AE_ASSERT_MSG(texture && texture->dsv != kInvalidDescriptor,
                      "depth attachment is not a depth buffer");
        if (!texture)
        {
            return;
        }
        AE_ASSERT_MSG(texture->state ==
                          (desc.depth.readOnly ? ResourceState::DepthRead : ResourceState::DepthWrite),
                      "depth attachment is in state {}", ToString(texture->state));
        dsv = m_device.GetDsvHeap().GetCpu(desc.depth.readOnly ? texture->dsvReadOnly : texture->dsv);
        dsvPtr = &dsv;
        if (desc.depth.load == LoadOp::Clear && !desc.depth.readOnly)
        {
            D3D12_CLEAR_FLAGS flags = D3D12_CLEAR_FLAG_DEPTH;
            if (GetFormatInfo(texture->desc.format).hasStencil)
            {
                flags |= D3D12_CLEAR_FLAG_STENCIL;
            }
            m_list->ClearDepthStencilView(dsv, flags, desc.depth.clearDepth, 0, 0, nullptr);
        }
        if (colorCount == 0)
        {
            width = texture->desc.width;
            height = texture->desc.height;
        }
    }

    m_list->OMSetRenderTargets(colorCount, colorCount > 0 ? rtvs : nullptr, FALSE, dsvPtr);
    SetViewport(0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height), 0.0f, 1.0f);
    SetScissor(0, 0, width, height);
    m_inRenderPass = true;
}

void D3D12CommandList::EndRenderPass()
{
    AE_ASSERT_MSG(m_inRenderPass, "EndRenderPass without BeginRenderPass");
    m_inRenderPass = false;
}

void D3D12CommandList::SetViewport(f32 x, f32 y, f32 width, f32 height, f32 minDepth, f32 maxDepth)
{
    const D3D12_VIEWPORT viewport{x, y, width, height, minDepth, maxDepth};
    m_list->RSSetViewports(1, &viewport);
}

void D3D12CommandList::SetScissor(i32 x, i32 y, u32 width, u32 height)
{
    const D3D12_RECT rect{x, y, x + static_cast<LONG>(width), y + static_cast<LONG>(height)};
    m_list->RSSetScissorRects(1, &rect);
}

void D3D12CommandList::SetPipeline(PipelineHandle handle)
{
    PipelineResource* pipeline = m_device.GetPipeline(handle);
    AE_ASSERT_MSG(pipeline, "SetPipeline with an invalid pipeline");
    if (pipeline)
    {
        m_list->SetPipelineState(pipeline->pipelineState.Get());
        m_list->IASetPrimitiveTopology(pipeline->topology);
    }
}

void D3D12CommandList::PushConstants(const void* data, u32 sizeBytes, u32 offsetBytes)
{
    AE_ASSERT_MSG(sizeBytes % 4 == 0 && offsetBytes % 4 == 0 &&
                      sizeBytes + offsetBytes <= kMaxPushConstantBytes,
                  "push constants must be 4-byte aligned and fit in {} bytes", kMaxPushConstantBytes);
    m_list->SetGraphicsRoot32BitConstants(0, sizeBytes / 4, data, offsetBytes / 4);
}

void D3D12CommandList::SetConstantBuffer(u32 slot, BufferHandle handle, u64 offset)
{
    AE_ASSERT(slot < kConstantBufferSlotCount);
    BufferResource* buffer = m_device.GetBuffer(handle);
    AE_ASSERT_MSG(buffer, "SetConstantBuffer with an invalid buffer");
    if (buffer)
    {
        m_list->SetGraphicsRootConstantBufferView(1 + slot, buffer->gpuAddress + offset);
    }
}

void D3D12CommandList::SetDynamicConstants(u32 slot, const void* data, u32 sizeBytes)
{
    AE_ASSERT(slot < kConstantBufferSlotCount);
    const DynamicAllocation allocation = m_device.AllocateDynamic(sizeBytes, kConstantBufferAlignment);
    if (allocation.IsValid())
    {
        std::memcpy(allocation.cpu, data, sizeBytes);
        m_list->SetGraphicsRootConstantBufferView(1 + slot, allocation.gpuAddress);
    }
}

DynamicAllocation D3D12CommandList::AllocateDynamic(u32 sizeBytes, u32 alignment)
{
    return m_device.AllocateDynamic(sizeBytes, alignment);
}

void D3D12CommandList::SetIndexBuffer(BufferHandle handle, IndexFormat format, u64 offset)
{
    BufferResource* buffer = m_device.GetBuffer(handle);
    AE_ASSERT_MSG(buffer, "SetIndexBuffer with an invalid buffer");
    if (buffer)
    {
        D3D12_INDEX_BUFFER_VIEW view{};
        view.BufferLocation = buffer->gpuAddress + offset;
        view.SizeInBytes = static_cast<UINT>(buffer->size - offset);
        view.Format = format == IndexFormat::U16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
        m_list->IASetIndexBuffer(&view);
    }
}

void D3D12CommandList::Draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance)
{
    FlushBarriers();
    m_list->DrawInstanced(vertexCount, instanceCount, firstVertex, firstInstance);
}

void D3D12CommandList::DrawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 baseVertex,
                                   u32 firstInstance)
{
    FlushBarriers();
    m_list->DrawIndexedInstanced(indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
}

void D3D12CommandList::CopyBuffer(BufferHandle dstHandle, u64 dstOffset, BufferHandle srcHandle,
                                  u64 srcOffset, u64 size)
{
    BufferResource* dst = m_device.GetBuffer(dstHandle);
    BufferResource* src = m_device.GetBuffer(srcHandle);
    AE_ASSERT_MSG(dst && src, "CopyBuffer with an invalid buffer");
    if (dst && src)
    {
        FlushBarriers();
        m_list->CopyBufferRegion(dst->resource.Get(), dstOffset, src->resource.Get(), srcOffset, size);
    }
}

void D3D12CommandList::CopyTextureToBuffer(BufferHandle dstHandle, TextureHandle srcHandle)
{
    BufferResource* dst = m_device.GetBuffer(dstHandle);
    TextureResource* src = m_device.GetTexture(srcHandle);
    AE_ASSERT_MSG(dst && src, "CopyTextureToBuffer with an invalid resource");
    if (!dst || !src)
    {
        return;
    }
    AE_ASSERT_MSG(src->state == ResourceState::CopySource, "source texture is in state {}",
                  ToString(src->state));
    FlushBarriers();

    const D3D12_RESOURCE_DESC resourceDesc = src->resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    m_device.GetNative()->GetCopyableFootprints(&resourceDesc, 0, 1, 0, &footprint, nullptr, nullptr,
                                                nullptr);

    D3D12_TEXTURE_COPY_LOCATION dstLocation{};
    dstLocation.pResource = dst->resource.Get();
    dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    dstLocation.PlacedFootprint = footprint;
    D3D12_TEXTURE_COPY_LOCATION srcLocation{};
    srcLocation.pResource = src->resource.Get();
    srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    srcLocation.SubresourceIndex = 0;
    m_list->CopyTextureRegion(&dstLocation, 0, 0, 0, &srcLocation, nullptr);
}

void D3D12CommandList::BeginEvent(std::string_view name)
{
    // PIX's ANSI event format (metadata 1): a null-terminated string.
    char text[128];
    const usize length = std::min(name.size(), sizeof(text) - 1);
    std::memcpy(text, name.data(), length);
    text[length] = '\0';
    m_list->BeginEvent(1, text, static_cast<UINT>(length + 1));
}

void D3D12CommandList::EndEvent()
{
    m_list->EndEvent();
}

} // namespace aether::rhi::d3d12
