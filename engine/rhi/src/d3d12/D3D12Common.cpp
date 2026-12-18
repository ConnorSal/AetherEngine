#include "D3D12Common.h"

#include <aether/core/Assert.h>

namespace aether::rhi::d3d12
{

bool CheckHr(HRESULT hr, std::string_view what)
{
    if (SUCCEEDED(hr))
    {
        return true;
    }
    AE_LOG_ERROR(kLogCategory, "{} failed (HRESULT 0x{:08X})", what, static_cast<u32>(hr));
    return false;
}

std::wstring ToWide(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<usize>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
}

std::string ToUtf8(const wchar_t* text)
{
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1)
    {
        return {};
    }
    std::string utf8(static_cast<usize>(length - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8.data(), length, nullptr, nullptr);
    return utf8;
}

void SetDebugName(ID3D12Object* object, std::string_view name)
{
    if (object && !name.empty())
    {
        object->SetName(ToWide(name).c_str());
    }
}

DXGI_FORMAT ToDxgiFormat(Format format)
{
    switch (format)
    {
    case Format::Unknown:
        return DXGI_FORMAT_UNKNOWN;
    case Format::R8G8B8A8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::R8G8B8A8_SRGB:
        return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case Format::B8G8R8A8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::B8G8R8A8_SRGB:
        return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case Format::R16G16B16A16_FLOAT:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::R32G32B32A32_FLOAT:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case Format::R11G11B10_FLOAT:
        return DXGI_FORMAT_R11G11B10_FLOAT;
    case Format::R32_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
    case Format::R32_UINT:
        return DXGI_FORMAT_R32_UINT;
    case Format::R16_UINT:
        return DXGI_FORMAT_R16_UINT;
    case Format::D32_FLOAT:
        return DXGI_FORMAT_D32_FLOAT;
    case Format::D24_UNORM_S8_UINT:
        return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case Format::R8_UNORM:
        return DXGI_FORMAT_R8_UNORM;
    case Format::BC1_UNORM:
        return DXGI_FORMAT_BC1_UNORM;
    case Format::BC1_SRGB:
        return DXGI_FORMAT_BC1_UNORM_SRGB;
    case Format::BC3_UNORM:
        return DXGI_FORMAT_BC3_UNORM;
    case Format::BC3_SRGB:
        return DXGI_FORMAT_BC3_UNORM_SRGB;
    case Format::BC4_UNORM:
        return DXGI_FORMAT_BC4_UNORM;
    case Format::BC5_UNORM:
        return DXGI_FORMAT_BC5_UNORM;
    case Format::BC6H_UF16:
        return DXGI_FORMAT_BC6H_UF16;
    case Format::BC7_UNORM:
        return DXGI_FORMAT_BC7_UNORM;
    case Format::BC7_SRGB:
        return DXGI_FORMAT_BC7_UNORM_SRGB;
    case Format::Count:
        break;
    }
    return DXGI_FORMAT_UNKNOWN;
}

DXGI_FORMAT ToDxgiResourceFormat(Format format, bool shaderResource)
{
    if (shaderResource)
    {
        if (format == Format::D32_FLOAT)
        {
            return DXGI_FORMAT_R32_TYPELESS;
        }
        if (format == Format::D24_UNORM_S8_UINT)
        {
            return DXGI_FORMAT_R24G8_TYPELESS;
        }
    }
    return ToDxgiFormat(format);
}

DXGI_FORMAT ToDxgiSrvFormat(Format format)
{
    if (format == Format::D32_FLOAT)
    {
        return DXGI_FORMAT_R32_FLOAT;
    }
    if (format == Format::D24_UNORM_S8_UINT)
    {
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    }
    return ToDxgiFormat(format);
}

D3D12_RESOURCE_STATES ToD3D12State(ResourceState state)
{
    switch (state)
    {
    case ResourceState::Common:
        return D3D12_RESOURCE_STATE_COMMON;
    case ResourceState::RenderTarget:
        return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case ResourceState::DepthWrite:
        return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    case ResourceState::DepthRead:
        return D3D12_RESOURCE_STATE_DEPTH_READ | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    case ResourceState::ShaderResource:
        return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    case ResourceState::UnorderedAccess:
        return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case ResourceState::CopySource:
        return D3D12_RESOURCE_STATE_COPY_SOURCE;
    case ResourceState::CopyDest:
        return D3D12_RESOURCE_STATE_COPY_DEST;
    case ResourceState::Present:
        return D3D12_RESOURCE_STATE_PRESENT;
    }
    return D3D12_RESOURCE_STATE_COMMON;
}

D3D12_COMPARISON_FUNC ToD3D12Compare(CompareOp op)
{
    switch (op)
    {
    case CompareOp::Never:
        return D3D12_COMPARISON_FUNC_NEVER;
    case CompareOp::Less:
        return D3D12_COMPARISON_FUNC_LESS;
    case CompareOp::LessEqual:
        return D3D12_COMPARISON_FUNC_LESS_EQUAL;
    case CompareOp::Equal:
        return D3D12_COMPARISON_FUNC_EQUAL;
    case CompareOp::GreaterEqual:
        return D3D12_COMPARISON_FUNC_GREATER_EQUAL;
    case CompareOp::Greater:
        return D3D12_COMPARISON_FUNC_GREATER;
    case CompareOp::Always:
        return D3D12_COMPARISON_FUNC_ALWAYS;
    }
    return D3D12_COMPARISON_FUNC_LESS_EQUAL;
}

// DescriptorHeap ------------------------------------------------------------------------------------------

bool DescriptorHeap::Initialize(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, u32 capacity,
                                bool shaderVisible, std::string_view name)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = type;
    desc.NumDescriptors = capacity;
    desc.Flags = shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (!CheckHr(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&m_heap)), "CreateDescriptorHeap"))
    {
        return false;
    }
    SetDebugName(m_heap.Get(), name);
    m_cpuStart = m_heap->GetCPUDescriptorHandleForHeapStart();
    if (shaderVisible)
    {
        m_gpuStart = m_heap->GetGPUDescriptorHandleForHeapStart();
    }
    m_increment = device->GetDescriptorHandleIncrementSize(type);
    m_capacity = capacity;
    m_next = 0;
    m_freeList.clear();
    return true;
}

void DescriptorHeap::Shutdown()
{
    m_heap.Reset();
    m_capacity = 0;
    m_next = 0;
    m_freeList.clear();
}

u32 DescriptorHeap::Allocate()
{
    if (!m_freeList.empty())
    {
        const u32 index = m_freeList.back();
        m_freeList.pop_back();
        return index;
    }
    if (m_next >= m_capacity)
    {
        AE_LOG_ERROR(kLogCategory, "Descriptor heap is full ({} descriptors)", m_capacity);
        return kInvalidDescriptor;
    }
    return m_next++;
}

void DescriptorHeap::Free(u32 index)
{
    if (index != kInvalidDescriptor)
    {
        AE_ASSERT(index < m_next);
        m_freeList.push_back(index);
    }
}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorHeap::GetCpu(u32 index) const
{
    return {m_cpuStart.ptr + static_cast<SIZE_T>(index) * m_increment};
}

D3D12_GPU_DESCRIPTOR_HANDLE DescriptorHeap::GetGpu(u32 index) const
{
    return {m_gpuStart.ptr + static_cast<UINT64>(index) * m_increment};
}

} // namespace aether::rhi::d3d12
