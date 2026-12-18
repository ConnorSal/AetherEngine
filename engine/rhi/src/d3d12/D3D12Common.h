#pragma once

// Private to the D3D12 backend: the only place D3D12 and DXGI headers are included.
#include <aether/core/Log.h>
#include <aether/rhi/RhiTypes.h>

// The D3D12 headers from the directx-headers package, not the Windows SDK's older copy: their
// D3D12_SDK_VERSION must match the Agility SDK runtime we ship (both 1.621), or the runtime refuses to load
// (0x887E0003).
#include <directx/d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <string>
#include <string_view>
#include <vector>

namespace aether::rhi::d3d12
{

using Microsoft::WRL::ComPtr;

inline constexpr std::string_view kLogCategory = "RHI";
inline constexpr u32 kInvalidDescriptor = 0xFFFFFFFFu;

// Logs `what` with the HRESULT and returns false when `hr` is a failure code.
bool CheckHr(HRESULT hr, std::string_view what);

std::wstring ToWide(std::string_view text);
std::string ToUtf8(const wchar_t* text);
void SetDebugName(ID3D12Object* object, std::string_view name);

DXGI_FORMAT ToDxgiFormat(Format format);
// Format of the resource itself: depth formats that are also sampled need a typeless resource.
DXGI_FORMAT ToDxgiResourceFormat(Format format, bool shaderResource);
// Format of a shader resource view (depth formats map to their colour equivalent).
DXGI_FORMAT ToDxgiSrvFormat(Format format);
D3D12_RESOURCE_STATES ToD3D12State(ResourceState state);
D3D12_COMPARISON_FUNC ToD3D12Compare(CompareOp op);

// A fixed-size descriptor heap with a free list. Indices are stable for the lifetime of a descriptor.
class DescriptorHeap
{
public:
    bool Initialize(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, u32 capacity, bool shaderVisible,
                    std::string_view name);
    void Shutdown();

    // Returns kInvalidDescriptor when the heap is full.
    u32 Allocate();
    void Free(u32 index);

    D3D12_CPU_DESCRIPTOR_HANDLE GetCpu(u32 index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE GetGpu(u32 index) const;
    ID3D12DescriptorHeap* GetHeap() const { return m_heap.Get(); }
    u32 GetAllocatedCount() const { return m_next - static_cast<u32>(m_freeList.size()); }

private:
    ComPtr<ID3D12DescriptorHeap> m_heap;
    D3D12_CPU_DESCRIPTOR_HANDLE m_cpuStart{};
    D3D12_GPU_DESCRIPTOR_HANDLE m_gpuStart{};
    u32 m_increment = 0;
    u32 m_capacity = 0;
    u32 m_next = 0;
    std::vector<u32> m_freeList;
};

} // namespace aether::rhi::d3d12
