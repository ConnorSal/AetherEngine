#include "D3D12Device.h"

#include <aether/core/Assert.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace aether::rhi::d3d12
{
namespace
{

constexpr u32 kRtvHeapSize = 1024;
constexpr u32 kDsvHeapSize = 256;
// Shader-visible CBV/SRV/UAV heap for bindless access. Tier 3 hardware allows up to 1,000,000.
constexpr u32 kResourceHeapSize = 65536;

constexpr u64 AlignUp(u64 value, u64 alignment)
{
    return (value + alignment - 1u) & ~(alignment - 1u);
}

// Folder of the running executable, with a trailing backslash.
std::wstring ExecutableDirectory()
{
    std::wstring path(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0)
        {
            return L".\\";
        }
        if (length < path.size())
        {
            path.resize(length);
            break;
        }
        path.resize(path.size() * 2);
    }
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring(L".\\") : path.substr(0, slash + 1);
}

// CreateDeviceFactory takes an ANSI path.
std::string NarrowPath(const std::wstring& path)
{
    const int size = WideCharToMultiByte(CP_ACP, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0,
                                         nullptr, nullptr);
    std::string result(static_cast<std::size_t>(size > 0 ? size : 0), '\0');
    if (size > 0)
    {
        WideCharToMultiByte(CP_ACP, 0, path.c_str(), static_cast<int>(path.size()), result.data(), size,
                            nullptr, nullptr);
    }
    return result;
}

D3D12_HEAP_PROPERTIES HeapProperties(D3D12_HEAP_TYPE type)
{
    D3D12_HEAP_PROPERTIES props{};
    props.Type = type;
    props.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
    props.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
    props.CreationNodeMask = 1;
    props.VisibleNodeMask = 1;
    return props;
}

D3D12_RESOURCE_DESC BufferResourceDesc(u64 size, D3D12_RESOURCE_FLAGS flags)
{
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Alignment = 0;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc = {1, 0};
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    return desc;
}

D3D12_RESOURCE_BARRIER TransitionBarrier(ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
                                         D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    return barrier;
}

void __stdcall DebugMessageCallback(D3D12_MESSAGE_CATEGORY /*category*/, D3D12_MESSAGE_SEVERITY severity,
                                    D3D12_MESSAGE_ID id, LPCSTR description, void* context)
{
    static_cast<D3D12Device*>(context)->OnDebugMessage(severity, id, description);
}

D3D12_STATIC_SAMPLER_DESC StaticSampler(u32 shaderRegister, D3D12_FILTER filter,
                                        D3D12_TEXTURE_ADDRESS_MODE mode)
{
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = filter;
    sampler.AddressU = mode;
    sampler.AddressV = mode;
    sampler.AddressW = mode;
    sampler.MipLODBias = 0.0f;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
    sampler.MinLOD = 0.0f;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister = shaderRegister;
    sampler.RegisterSpace = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    return sampler;
}

D3D12_BLEND_DESC BlendDesc(BlendMode mode, u32 colorCount)
{
    D3D12_BLEND_DESC desc{};
    desc.AlphaToCoverageEnable = FALSE;
    desc.IndependentBlendEnable = FALSE;
    D3D12_RENDER_TARGET_BLEND_DESC rt{};
    rt.BlendEnable = mode != BlendMode::Opaque;
    rt.LogicOpEnable = FALSE;
    rt.SrcBlend = D3D12_BLEND_ONE;
    rt.DestBlend = D3D12_BLEND_ZERO;
    rt.BlendOp = D3D12_BLEND_OP_ADD;
    rt.SrcBlendAlpha = D3D12_BLEND_ONE;
    rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    rt.LogicOp = D3D12_LOGIC_OP_NOOP;
    rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    switch (mode)
    {
    case BlendMode::Opaque:
        break;
    case BlendMode::AlphaBlend:
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        break;
    case BlendMode::Premultiplied:
        rt.SrcBlend = D3D12_BLEND_ONE;
        rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        break;
    case BlendMode::Additive:
        rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D12_BLEND_ONE;
        rt.DestBlendAlpha = D3D12_BLEND_ONE;
        break;
    }
    for (u32 i = 0; i < colorCount && i < kMaxColorAttachments; ++i)
    {
        desc.RenderTarget[i] = rt;
    }
    return desc;
}

} // namespace

D3D12Device::D3D12Device() = default;

D3D12Device::~D3D12Device()
{
    WaitIdle();
    m_commandList.reset();

    m_buffers.ForEach([this](BufferHandle, BufferResource& buffer) { m_resourceHeap.Free(buffer.srv); });
    m_textures.ForEach(
        [this](TextureHandle, TextureResource& texture)
        {
            m_rtvHeap.Free(texture.rtv);
            m_dsvHeap.Free(texture.dsv);
            m_dsvHeap.Free(texture.dsvReadOnly);
            m_resourceHeap.Free(texture.srv);
        });
    m_buffers = {};
    m_textures = {};
    m_pipelines = {};
    m_pendingReleases.clear();
    m_ring.Reset();

    if (m_hasDebugCallback)
    {
        ComPtr<ID3D12InfoQueue1> infoQueue;
        if (SUCCEEDED(m_device.As(&infoQueue)))
        {
            infoQueue->UnregisterMessageCallback(m_debugCallbackCookie);
        }
    }
    if (m_fenceEvent)
    {
        CloseHandle(m_fenceEvent);
    }
}

void D3D12Device::LoadAgilityRuntime()
{
    // Ask for the Agility SDK runtime copied to <exe>/D3D12/ (see engine/rhi/CMakeLists.txt). Unlike the
    // D3D12SDKVersion export, this fails softly: on an OS that refuses the redistributable (Windows Server,
    // old Windows 10 builds) we keep the OS runtime instead of losing D3D12 altogether.
    //
    // The path is built from the executable's own folder, so it doesn't depend on the working directory the
    // program was started from.
    const std::wstring sdkDirWide = ExecutableDirectory() + L"D3D12\\";
    const std::string sdkDir = NarrowPath(sdkDirWide);
    const bool coreFound =
        GetFileAttributesW((sdkDirWide + L"D3D12Core.dll").c_str()) != INVALID_FILE_ATTRIBUTES;

    HMODULE d3d12 = GetModuleHandleW(L"d3d12.dll");
    const auto getInterface = d3d12 ? reinterpret_cast<PFN_D3D12_GET_INTERFACE>(
                                          reinterpret_cast<void*>(GetProcAddress(d3d12, "D3D12GetInterface")))
                                    : nullptr;
    ComPtr<ID3D12SDKConfiguration> config;
    ComPtr<ID3D12SDKConfiguration1> config1;
    HRESULT hr =
        getInterface ? getInterface(CLSID_D3D12SDKConfiguration, IID_PPV_ARGS(&config)) : E_NOINTERFACE;
    if (SUCCEEDED(hr))
    {
        hr = config.As(&config1);
    }
    if (SUCCEEDED(hr))
    {
        hr = config1->CreateDeviceFactory(D3D12_SDK_VERSION, sdkDir.c_str(), IID_PPV_ARGS(&m_deviceFactory));
    }
    if (SUCCEEDED(hr))
    {
        AE_LOG_INFO(kLogCategory, "Using the D3D12 Agility SDK runtime 1.{} from '{}'", D3D12_SDK_VERSION,
                    sdkDir);
    }
    else
    {
        m_deviceFactory.Reset();
        AE_LOG_WARN(
            kLogCategory,
            "Agility SDK runtime 1.{} not available from '{}' (HRESULT 0x{:08X}{}); using the OS D3D12 "
            "runtime",
            D3D12_SDK_VERSION, sdkDir, static_cast<u32>(hr),
            coreFound ? "" : ", D3D12Core.dll is missing there");
    }
}

bool D3D12Device::Initialize(const DeviceDesc& desc)
{
    m_desc = desc;
    LoadAgilityRuntime();

    if (desc.enableDebugLayer)
    {
        ComPtr<ID3D12Debug> debug;
        const HRESULT debugHr =
            m_deviceFactory
                ? m_deviceFactory->GetConfigurationInterface(CLSID_D3D12Debug, IID_PPV_ARGS(&debug))
                : D3D12GetDebugInterface(IID_PPV_ARGS(&debug));
        if (SUCCEEDED(debugHr))
        {
            debug->EnableDebugLayer();
            AE_LOG_INFO(kLogCategory, "D3D12 debug layer enabled");
            if (desc.enableGpuValidation)
            {
                ComPtr<ID3D12Debug1> debug1;
                if (SUCCEEDED(debug.As(&debug1)))
                {
                    debug1->SetEnableGPUBasedValidation(TRUE);
                    AE_LOG_INFO(kLogCategory, "D3D12 GPU-based validation enabled");
                }
            }
        }
        else
        {
            AE_LOG_WARN(kLogCategory,
                        "D3D12 debug layer requested but not available (HRESULT 0x{:08X}; is "
                        "D3D12\\d3d12SDKLayers.dll next to the executable?)",
                        static_cast<u32>(debugHr));
        }
    }

    if (!CreateFactory(desc.enableDebugLayer) || !PickAdapter(desc.useWarp))
    {
        return false;
    }
    if (desc.enableDebugLayer)
    {
        SetupDebugMessages();
    }

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
    if (!CheckHr(m_device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_queue)), "CreateCommandQueue"))
    {
        return false;
    }
    SetDebugName(m_queue.Get(), "Direct queue");

    if (!CheckHr(m_device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_fence)), "CreateFence"))
    {
        return false;
    }
    m_fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_fenceEvent)
    {
        AE_LOG_ERROR(kLogCategory, "CreateEvent failed");
        return false;
    }

    if (!m_rtvHeap.Initialize(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvHeapSize, false,
                              "RTV heap") ||
        !m_dsvHeap.Initialize(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kDsvHeapSize, false,
                              "DSV heap") ||
        !m_resourceHeap.Initialize(m_device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kResourceHeapSize,
                                   true, "Bindless resource heap"))
    {
        return false;
    }

    for (FrameContext& frame : m_frames)
    {
        if (!CheckHr(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                      IID_PPV_ARGS(&frame.allocator)),
                     "CreateCommandAllocator"))
        {
            return false;
        }
    }
    if (!CheckHr(m_device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                  IID_PPV_ARGS(&m_immediateAllocator)),
                 "CreateCommandAllocator") ||
        !CheckHr(m_device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, m_immediateAllocator.Get(),
                                             nullptr, IID_PPV_ARGS(&m_immediateList)),
                 "CreateCommandList"))
    {
        return false;
    }
    m_immediateList->Close();
    SetDebugName(m_immediateList.Get(), "Immediate upload list");

    if (!CreateRootSignature() || !CreateDynamicRing(desc.dynamicMemoryPerFrame))
    {
        return false;
    }

    m_commandList = std::make_unique<D3D12CommandList>(*this);
    return m_commandList->Initialize();
}

bool D3D12Device::CreateFactory(bool debug)
{
    ComPtr<IDXGIFactory2> factory;
    HRESULT hr = E_FAIL;
    if (debug)
    {
        // Needs the DXGI debug layer from the Windows "Graphics Tools" optional feature; fall back without
        // it.
        hr = CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory));
    }
    if (FAILED(hr))
    {
        hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    }
    if (!CheckHr(hr, "CreateDXGIFactory2"))
    {
        return false;
    }
    if (FAILED(factory.As(&m_factory)))
    {
        AE_LOG_ERROR(kLogCategory,
                     "DXGI 1.6 is not available. AetherEngine needs Windows 10 version 1803 or newer");
        return false;
    }
    return true;
}

bool D3D12Device::CreateDeviceForAdapter(IDXGIAdapter1* adapter)
{
    DXGI_ADAPTER_DESC1 adapterDesc{};
    adapter->GetDesc1(&adapterDesc);
    const std::string name = ToUtf8(adapterDesc.Description);

    ComPtr<ID3D12Device> device;
    const HRESULT hr =
        m_deviceFactory
            ? m_deviceFactory->CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))
            : D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device));
    if (FAILED(hr))
    {
        AE_LOG_WARN(kLogCategory,
                    "Skipping adapter '{}': no Direct3D 12 feature level 12_0 (HRESULT 0x{:08X})", name,
                    static_cast<u32>(hr));
        return false;
    }
    m_device = device;
    if (!CheckFeatures())
    {
        AE_LOG_WARN(kLogCategory, "Skipping adapter '{}': missing required features", name);
        m_device.Reset();
        return false;
    }

    m_info.adapterName = name;
    m_info.dedicatedVideoMemory = adapterDesc.DedicatedVideoMemory;
    m_info.isSoftware = (adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    m_adapter = adapter;
    AE_LOG_INFO(kLogCategory, "Using adapter '{}' ({} MB video memory)", name,
                adapterDesc.DedicatedVideoMemory / (1024u * 1024u));
    return true;
}

bool D3D12Device::PickAdapter(bool useWarp)
{
    if (useWarp)
    {
        ComPtr<IDXGIAdapter1> warp;
        if (SUCCEEDED(m_factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) && CreateDeviceForAdapter(warp.Get()))
        {
            return true;
        }
        AE_LOG_ERROR(kLogCategory, "The WARP software adapter does not support what AetherEngine needs");
        return false;
    }

    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; m_factory->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                           IID_PPV_ARGS(&adapter)) != DXGI_ERROR_NOT_FOUND;
         ++i)
    {
        DXGI_ADAPTER_DESC1 adapterDesc{};
        adapter->GetDesc1(&adapterDesc);
        if ((adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
        {
            continue;
        }
        if (CreateDeviceForAdapter(adapter.Get()))
        {
            return true;
        }
    }
    AE_LOG_ERROR(kLogCategory,
                 "No GPU supports Direct3D 12 with shader model 6.6 and resource binding tier 3. "
                 "Update your graphics driver, or run with --warp to use the software rasterizer");
    return false;
}

bool D3D12Device::CheckFeatures()
{
    D3D12_FEATURE_DATA_SHADER_MODEL shaderModel{D3D_SHADER_MODEL_6_6};
    if (FAILED(
            m_device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shaderModel, sizeof(shaderModel))) ||
        shaderModel.HighestShaderModel < D3D_SHADER_MODEL_6_6)
    {
        AE_LOG_WARN(kLogCategory, "Shader model 6.6 is not supported (highest: 0x{:X})",
                    static_cast<u32>(shaderModel.HighestShaderModel));
        return false;
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    if (FAILED(m_device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) ||
        options.ResourceBindingTier < D3D12_RESOURCE_BINDING_TIER_3)
    {
        AE_LOG_WARN(kLogCategory, "Resource binding tier 3 is not supported");
        return false;
    }
    return true;
}

void D3D12Device::SetupDebugMessages()
{
    ComPtr<ID3D12InfoQueue> infoQueue;
    if (FAILED(m_device.As(&infoQueue)))
    {
        return;
    }
    // Clearing with a colour other than the optimized clear value is legal and only a performance hint.
    D3D12_MESSAGE_ID denied[] = {
        D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
        D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
    };
    D3D12_INFO_QUEUE_FILTER filter{};
    filter.DenyList.NumIDs = static_cast<UINT>(std::size(denied));
    filter.DenyList.pIDList = denied;
    infoQueue->PushStorageFilter(&filter);

    ComPtr<ID3D12InfoQueue1> infoQueue1;
    if (SUCCEEDED(infoQueue.As(&infoQueue1)) &&
        SUCCEEDED(infoQueue1->RegisterMessageCallback(&DebugMessageCallback, D3D12_MESSAGE_CALLBACK_FLAG_NONE,
                                                      this, &m_debugCallbackCookie)))
    {
        m_hasDebugCallback = true;
    }
    else
    {
        AE_LOG_WARN(kLogCategory,
                    "D3D12 debug messages cannot be forwarded to the log (ID3D12InfoQueue1 missing); "
                    "they still appear in the debugger output");
    }
}

void D3D12Device::OnDebugMessage(D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id, const char* text)
{
    constexpr std::string_view category = "D3D12";
    switch (severity)
    {
    case D3D12_MESSAGE_SEVERITY_CORRUPTION:
    case D3D12_MESSAGE_SEVERITY_ERROR:
        ++m_debugErrorCount;
        AE_LOG_ERROR(category, "{} (id {})", text, static_cast<int>(id));
        break;
    case D3D12_MESSAGE_SEVERITY_WARNING:
        AE_LOG_WARN(category, "{} (id {})", text, static_cast<int>(id));
        break;
    default:
        AE_LOG_DEBUG(category, "{}", text);
        break;
    }
}

bool D3D12Device::CreateRootSignature()
{
    D3D12_ROOT_PARAMETER1 params[1 + kConstantBufferSlotCount]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.RegisterSpace = 0;
    params[0].Constants.Num32BitValues = kMaxPushConstantBytes / 4;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    for (u32 slot = 0; slot < kConstantBufferSlotCount; ++slot)
    {
        D3D12_ROOT_PARAMETER1& param = params[1 + slot];
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        param.Descriptor.ShaderRegister = 1 + slot;
        param.Descriptor.RegisterSpace = 0;
        param.Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_DATA_STATIC_WHILE_SET_AT_EXECUTE;
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    }

    // Must match the sampler declarations in engine/render/shaders/Common.hlsli.
    const D3D12_STATIC_SAMPLER_DESC samplers[] = {
        StaticSampler(0, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_WRAP),
        StaticSampler(1, D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
        StaticSampler(2, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_WRAP),
        StaticSampler(3, D3D12_FILTER_MIN_MAG_MIP_POINT, D3D12_TEXTURE_ADDRESS_MODE_CLAMP),
    };

    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc{};
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = static_cast<UINT>(std::size(params));
    desc.Desc_1_1.pParameters = params;
    desc.Desc_1_1.NumStaticSamplers = static_cast<UINT>(std::size(samplers));
    desc.Desc_1_1.pStaticSamplers = samplers;
    desc.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED;

    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    if (FAILED(D3D12SerializeVersionedRootSignature(&desc, &blob, &error)))
    {
        AE_LOG_ERROR(kLogCategory, "Root signature serialization failed: {}",
                     error ? static_cast<const char*>(error->GetBufferPointer()) : "unknown error");
        return false;
    }
    if (!CheckHr(m_device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                               IID_PPV_ARGS(&m_rootSignature)),
                 "CreateRootSignature"))
    {
        return false;
    }
    SetDebugName(m_rootSignature.Get(), "Bindless root signature");
    return true;
}

bool D3D12Device::CreateDynamicRing(u32 bytesPerFrame)
{
    m_ringBytesPerFrame = static_cast<u32>(AlignUp(bytesPerFrame, kConstantBufferAlignment));
    const u64 totalSize = static_cast<u64>(m_ringBytesPerFrame) * kMaxFramesInFlight;

    const D3D12_HEAP_PROPERTIES heap = HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
    const D3D12_RESOURCE_DESC desc = BufferResourceDesc(totalSize, D3D12_RESOURCE_FLAG_NONE);
    if (!CheckHr(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                   IID_PPV_ARGS(&m_ring)),
                 "Create dynamic upload ring"))
    {
        return false;
    }
    SetDebugName(m_ring.Get(), "Dynamic upload ring");

    const D3D12_RANGE noRead{0, 0};
    void* mapped = nullptr;
    if (!CheckHr(m_ring->Map(0, &noRead, &mapped), "Map dynamic upload ring"))
    {
        return false;
    }
    m_ringMapped = static_cast<u8*>(mapped);
    m_ringGpuAddress = m_ring->GetGPUVirtualAddress();

    m_ringSrv = m_resourceHeap.Allocate();
    if (m_ringSrv == kInvalidDescriptor)
    {
        return false;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R32_TYPELESS;
    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.FirstElement = 0;
    srv.Buffer.NumElements = static_cast<UINT>(totalSize / 4u);
    srv.Buffer.StructureByteStride = 0;
    srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    m_device->CreateShaderResourceView(m_ring.Get(), &srv, m_resourceHeap.GetCpu(m_ringSrv));
    return true;
}

template<typename RecordFn>
bool D3D12Device::ExecuteImmediate(RecordFn&& record)
{
    if (FAILED(m_immediateAllocator->Reset()) ||
        FAILED(m_immediateList->Reset(m_immediateAllocator.Get(), nullptr)))
    {
        AE_LOG_ERROR(kLogCategory, "Could not reset the immediate command list");
        return false;
    }
    record(m_immediateList.Get());
    if (!CheckHr(m_immediateList->Close(), "Close immediate command list"))
    {
        return false;
    }
    ID3D12CommandList* lists[] = {m_immediateList.Get()};
    m_queue->ExecuteCommandLists(1, lists);
    u64 value = 0;
    Signal(value);
    WaitForFence(value);
    return true;
}

// Resources ----------------------------------------------------------------------------------------------

BufferHandle D3D12Device::CreateBuffer(const BufferDesc& desc, const void* initialData)
{
    if (desc.size == 0)
    {
        AE_LOG_ERROR(kLogCategory, "CreateBuffer '{}': size is 0", desc.debugName);
        return {};
    }
    u64 size = AlignUp(desc.size, 4);
    if (HasFlag(desc.usage, BufferUsage::Constant))
    {
        size = AlignUp(size, kConstantBufferAlignment);
    }

    D3D12_HEAP_TYPE heapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON;
    if (desc.memory == MemoryType::Upload)
    {
        heapType = D3D12_HEAP_TYPE_UPLOAD;
        initialState = D3D12_RESOURCE_STATE_GENERIC_READ;
    }
    else if (desc.memory == MemoryType::Readback)
    {
        heapType = D3D12_HEAP_TYPE_READBACK;
        initialState = D3D12_RESOURCE_STATE_COPY_DEST;
    }
    const D3D12_RESOURCE_FLAGS flags = HasFlag(desc.usage, BufferUsage::UnorderedAccess)
                                           ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
                                           : D3D12_RESOURCE_FLAG_NONE;

    BufferResource buffer;
    buffer.size = size;
    buffer.stride = desc.stride;
    buffer.usage = desc.usage;
    buffer.memory = desc.memory;

    const D3D12_HEAP_PROPERTIES heap = HeapProperties(heapType);
    const D3D12_RESOURCE_DESC resourceDesc = BufferResourceDesc(size, flags);
    if (!CheckHr(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resourceDesc, initialState,
                                                   nullptr, IID_PPV_ARGS(&buffer.resource)),
                 "CreateBuffer"))
    {
        return {};
    }
    SetDebugName(buffer.resource.Get(), desc.debugName);
    buffer.gpuAddress = buffer.resource->GetGPUVirtualAddress();

    if (desc.memory != MemoryType::GpuOnly)
    {
        const D3D12_RANGE noRead{0, 0};
        if (!CheckHr(buffer.resource->Map(0, desc.memory == MemoryType::Upload ? &noRead : nullptr,
                                          &buffer.mapped),
                     "Map buffer"))
        {
            return {};
        }
    }

    if (HasFlag(desc.usage, BufferUsage::ShaderResource))
    {
        buffer.srv = m_resourceHeap.Allocate();
        if (buffer.srv == kInvalidDescriptor)
        {
            return {};
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.FirstElement = 0;
        if (desc.stride > 0)
        {
            srv.Format = DXGI_FORMAT_UNKNOWN;
            srv.Buffer.NumElements = static_cast<UINT>(desc.size / desc.stride);
            srv.Buffer.StructureByteStride = desc.stride;
            srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
        }
        else
        {
            srv.Format = DXGI_FORMAT_R32_TYPELESS;
            srv.Buffer.NumElements = static_cast<UINT>(size / 4u);
            srv.Buffer.StructureByteStride = 0;
            srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        }
        m_device->CreateShaderResourceView(buffer.resource.Get(), &srv, m_resourceHeap.GetCpu(buffer.srv));
    }

    if (initialData)
    {
        if (buffer.mapped)
        {
            std::memcpy(buffer.mapped, initialData, desc.size);
        }
        else
        {
            ComPtr<ID3D12Resource> staging;
            const D3D12_HEAP_PROPERTIES uploadHeap = HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
            const D3D12_RESOURCE_DESC stagingDesc = BufferResourceDesc(size, D3D12_RESOURCE_FLAG_NONE);
            void* mapped = nullptr;
            if (!CheckHr(m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                                                           D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                           IID_PPV_ARGS(&staging)),
                         "Create staging buffer") ||
                !CheckHr(staging->Map(0, nullptr, &mapped), "Map staging buffer"))
            {
                m_resourceHeap.Free(buffer.srv);
                return {};
            }
            std::memcpy(mapped, initialData, desc.size);
            staging->Unmap(0, nullptr);
            // Buffers promote to COPY_DEST on first use and decay back to COMMON when the list finishes.
            ExecuteImmediate(
                [&](ID3D12GraphicsCommandList* list)
                { list->CopyBufferRegion(buffer.resource.Get(), 0, staging.Get(), 0, desc.size); });
        }
    }

    return m_buffers.Allocate(std::move(buffer));
}

bool D3D12Device::CreateTextureViews(TextureResource& texture)
{
    const TextureDesc& desc = texture.desc;
    if (HasFlag(desc.usage, TextureUsage::RenderTarget))
    {
        texture.rtv = m_rtvHeap.Allocate();
        if (texture.rtv == kInvalidDescriptor)
        {
            return false;
        }
        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = ToDxgiFormat(desc.format);
        rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        m_device->CreateRenderTargetView(texture.resource.Get(), &rtv, m_rtvHeap.GetCpu(texture.rtv));
    }
    if (HasFlag(desc.usage, TextureUsage::DepthStencil))
    {
        texture.dsv = m_dsvHeap.Allocate();
        texture.dsvReadOnly = m_dsvHeap.Allocate();
        if (texture.dsv == kInvalidDescriptor || texture.dsvReadOnly == kInvalidDescriptor)
        {
            return false;
        }
        D3D12_DEPTH_STENCIL_VIEW_DESC dsv{};
        dsv.Format = ToDxgiFormat(desc.format);
        dsv.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        dsv.Flags = D3D12_DSV_FLAG_NONE;
        m_device->CreateDepthStencilView(texture.resource.Get(), &dsv, m_dsvHeap.GetCpu(texture.dsv));
        dsv.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        if (GetFormatInfo(desc.format).hasStencil)
        {
            dsv.Flags |= D3D12_DSV_FLAG_READ_ONLY_STENCIL;
        }
        m_device->CreateDepthStencilView(texture.resource.Get(), &dsv, m_dsvHeap.GetCpu(texture.dsvReadOnly));
    }
    if (HasFlag(desc.usage, TextureUsage::ShaderResource))
    {
        texture.srv = m_resourceHeap.Allocate();
        if (texture.srv == kInvalidDescriptor)
        {
            return false;
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = ToDxgiSrvFormat(desc.format);
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (desc.format == Format::R8_UNORM || desc.format == Format::BC4_UNORM)
        {
            // Single-channel textures read as grey (r, r, r, 1), so previews show them as they are; shaders
            // that want the value read .r as before.
            srv.Shader4ComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
                D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
        }
        srv.Texture2D.MostDetailedMip = 0;
        srv.Texture2D.MipLevels = desc.mipLevels;
        m_device->CreateShaderResourceView(texture.resource.Get(), &srv, m_resourceHeap.GetCpu(texture.srv));
    }
    return true;
}

TextureHandle D3D12Device::CreateTexture(const TextureDesc& desc,
                                         std::span<const TextureSubresourceData> initialData)
{
    if (desc.width == 0 || desc.height == 0 || desc.format == Format::Unknown ||
        desc.usage == TextureUsage::None)
    {
        AE_LOG_ERROR(kLogCategory, "CreateTexture '{}': invalid description ({}x{}, format {})",
                     desc.debugName, desc.width, desc.height, GetFormatInfo(desc.format).name);
        return {};
    }
    const bool isRenderTarget = HasFlag(desc.usage, TextureUsage::RenderTarget);
    const bool isDepth = HasFlag(desc.usage, TextureUsage::DepthStencil);
    const bool isShaderResource = HasFlag(desc.usage, TextureUsage::ShaderResource);
    const FormatInfo& formatInfo = GetFormatInfo(desc.format);
    if (formatInfo.isCompressed && (desc.usage != TextureUsage::ShaderResource || desc.width % 4 != 0 ||
                                    desc.height % 4 != 0))
    {
        AE_LOG_ERROR(kLogCategory,
                     "CreateTexture '{}': block-compressed textures must be sampled only and a multiple of "
                     "4 pixels in size ({}x{})",
                     desc.debugName, desc.width, desc.height);
        return {};
    }
    if (!initialData.empty() && initialData.size() != desc.mipLevels)
    {
        AE_LOG_ERROR(kLogCategory, "CreateTexture '{}': initial data for {} of {} mip levels", desc.debugName,
                     initialData.size(), desc.mipLevels);
        return {};
    }
    if (isDepth != IsDepthFormat(desc.format))
    {
        AE_LOG_ERROR(kLogCategory,
                     "CreateTexture '{}': DepthStencil usage needs a depth format and vice versa",
                     desc.debugName);
        return {};
    }

    D3D12_RESOURCE_DESC resourceDesc{};
    resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resourceDesc.Width = desc.width;
    resourceDesc.Height = desc.height;
    resourceDesc.DepthOrArraySize = 1;
    resourceDesc.MipLevels = desc.mipLevels;
    resourceDesc.Format = ToDxgiResourceFormat(desc.format, isShaderResource);
    resourceDesc.SampleDesc = {1, 0};
    resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
    if (isRenderTarget)
    {
        resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    }
    if (isDepth)
    {
        resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (!isShaderResource)
        {
            resourceDesc.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        }
    }
    if (HasFlag(desc.usage, TextureUsage::UnorderedAccess))
    {
        resourceDesc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }

    D3D12_CLEAR_VALUE clearValue{};
    const D3D12_CLEAR_VALUE* clearValuePtr = nullptr;
    if (isRenderTarget || isDepth)
    {
        clearValue.Format = ToDxgiFormat(desc.format);
        if (isDepth)
        {
            clearValue.DepthStencil.Depth = desc.clearValue.depth;
            clearValue.DepthStencil.Stencil = desc.clearValue.stencil;
        }
        else
        {
            clearValue.Color[0] = desc.clearValue.color.x;
            clearValue.Color[1] = desc.clearValue.color.y;
            clearValue.Color[2] = desc.clearValue.color.z;
            clearValue.Color[3] = desc.clearValue.color.w;
        }
        clearValuePtr = &clearValue;
    }

    TextureResource texture;
    texture.desc = desc;
    texture.desc.debugName = {};
    texture.state = !initialData.empty() ? ResourceState::CopyDest
                    : isDepth        ? ResourceState::DepthWrite
                    : isRenderTarget ? ResourceState::RenderTarget
                                     : ResourceState::Common;

    const D3D12_HEAP_PROPERTIES heap = HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
    if (!CheckHr(m_device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &resourceDesc,
                                                   ToD3D12State(texture.state), clearValuePtr,
                                                   IID_PPV_ARGS(&texture.resource)),
                 "CreateTexture"))
    {
        return {};
    }
    SetDebugName(texture.resource.Get(), desc.debugName);

    if (!CreateTextureViews(texture))
    {
        DestroyViews(texture);
        return {};
    }

    if (!initialData.empty())
    {
        const u32 mipCount = static_cast<u32>(initialData.size());
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(mipCount);
        std::vector<UINT> numRows(mipCount);
        std::vector<UINT64> rowSizes(mipCount);
        UINT64 totalBytes = 0;
        m_device->GetCopyableFootprints(&resourceDesc, 0, mipCount, 0, footprints.data(), numRows.data(),
                                        rowSizes.data(), &totalBytes);

        ComPtr<ID3D12Resource> staging;
        const D3D12_HEAP_PROPERTIES uploadHeap = HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
        const D3D12_RESOURCE_DESC stagingDesc = BufferResourceDesc(totalBytes, D3D12_RESOURCE_FLAG_NONE);
        void* mapped = nullptr;
        if (!CheckHr(m_device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &stagingDesc,
                                                       D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                                                       IID_PPV_ARGS(&staging)),
                     "Create texture staging buffer") ||
            !CheckHr(staging->Map(0, nullptr, &mapped), "Map texture staging buffer"))
        {
            DestroyViews(texture);
            return {};
        }
        for (u32 mip = 0; mip < mipCount; ++mip)
        {
            const u32 mipWidth = std::max(1u, desc.width >> mip);
            const u32 srcPitch = initialData[mip].rowPitch != 0 ? initialData[mip].rowPitch
                                                                : GetTightRowPitch(desc.format, mipWidth);
            const auto* src = static_cast<const u8*>(initialData[mip].data);
            auto* dst = static_cast<u8*>(mapped) + footprints[mip].Offset;
            for (UINT row = 0; row < numRows[mip]; ++row)
            {
                std::memcpy(dst + static_cast<usize>(row) * footprints[mip].Footprint.RowPitch,
                            src + static_cast<usize>(row) * srcPitch, static_cast<usize>(rowSizes[mip]));
            }
        }
        staging->Unmap(0, nullptr);

        const ResourceState finalState =
            isShaderResource ? ResourceState::ShaderResource : ResourceState::Common;
        ExecuteImmediate(
            [&](ID3D12GraphicsCommandList* list)
            {
                for (u32 mip = 0; mip < mipCount; ++mip)
                {
                    D3D12_TEXTURE_COPY_LOCATION dstLocation{};
                    dstLocation.pResource = texture.resource.Get();
                    dstLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    dstLocation.SubresourceIndex = mip;
                    D3D12_TEXTURE_COPY_LOCATION srcLocation{};
                    srcLocation.pResource = staging.Get();
                    srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    srcLocation.PlacedFootprint = footprints[mip];
                    list->CopyTextureRegion(&dstLocation, 0, 0, 0, &srcLocation, nullptr);
                }
                const D3D12_RESOURCE_BARRIER barrier = TransitionBarrier(
                    texture.resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, ToD3D12State(finalState));
                list->ResourceBarrier(1, &barrier);
            });
        texture.state = finalState;
    }

    return m_textures.Allocate(std::move(texture));
}

TextureHandle D3D12Device::RegisterExternalTexture(ComPtr<ID3D12Resource> resource, const TextureDesc& desc,
                                                   ResourceState state)
{
    TextureResource texture;
    texture.resource = std::move(resource);
    texture.desc = desc;
    texture.desc.debugName = {};
    texture.state = state;
    if (!CreateTextureViews(texture))
    {
        return {};
    }
    return m_textures.Allocate(std::move(texture));
}

void D3D12Device::DestroyViews(TextureResource& texture)
{
    m_rtvHeap.Free(texture.rtv);
    m_dsvHeap.Free(texture.dsv);
    m_dsvHeap.Free(texture.dsvReadOnly);
    m_resourceHeap.Free(texture.srv);
    texture.rtv = texture.dsv = texture.dsvReadOnly = texture.srv = kInvalidDescriptor;
}

void D3D12Device::DestroyImmediately(TextureHandle handle)
{
    if (TextureResource* texture = m_textures.Get(handle))
    {
        m_rtvHeap.Free(texture->rtv);
        m_dsvHeap.Free(texture->dsv);
        m_dsvHeap.Free(texture->dsvReadOnly);
        m_resourceHeap.Free(texture->srv);
        m_textures.Free(handle);
    }
}

PipelineHandle D3D12Device::CreateGraphicsPipeline(const GraphicsPipelineDesc& desc)
{
    if (desc.vertexShader.empty())
    {
        AE_LOG_ERROR(kLogCategory, "CreateGraphicsPipeline '{}': no vertex shader", desc.debugName);
        return {};
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = m_rootSignature.Get();
    pso.VS = {desc.vertexShader.data(), desc.vertexShader.size()};
    pso.PS = {desc.pixelShader.data(), desc.pixelShader.size()};
    pso.BlendState = BlendDesc(desc.blend, desc.colorCount);
    pso.SampleMask = 0xFFFFFFFFu;

    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = desc.cull == CullMode::None    ? D3D12_CULL_MODE_NONE
                                   : desc.cull == CullMode::Front ? D3D12_CULL_MODE_FRONT
                                                                  : D3D12_CULL_MODE_BACK;
    pso.RasterizerState.FrontCounterClockwise = desc.frontCounterClockwise ? TRUE : FALSE;
    pso.RasterizerState.DepthBias = 0;
    pso.RasterizerState.DepthBiasClamp = 0.0f;
    pso.RasterizerState.SlopeScaledDepthBias = 0.0f;
    pso.RasterizerState.DepthClipEnable = TRUE;
    pso.RasterizerState.MultisampleEnable = FALSE;
    pso.RasterizerState.AntialiasedLineEnable = FALSE;
    pso.RasterizerState.ForcedSampleCount = 0;
    pso.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

    pso.DepthStencilState.DepthEnable = desc.depth.testEnable ? TRUE : FALSE;
    pso.DepthStencilState.DepthWriteMask =
        desc.depth.writeEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    pso.DepthStencilState.DepthFunc = ToD3D12Compare(desc.depth.compare);
    pso.DepthStencilState.StencilEnable = FALSE;

    pso.InputLayout = {nullptr, 0};
    pso.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    switch (desc.topology)
    {
    case PrimitiveTopology::TriangleList:
    case PrimitiveTopology::TriangleStrip:
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        break;
    case PrimitiveTopology::LineList:
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
        break;
    }
    pso.NumRenderTargets = desc.colorCount;
    for (u32 i = 0; i < desc.colorCount && i < kMaxColorAttachments; ++i)
    {
        pso.RTVFormats[i] = ToDxgiFormat(desc.colorFormats[i]);
    }
    pso.DSVFormat = ToDxgiFormat(desc.depthFormat);
    pso.SampleDesc = {1, 0};
    pso.NodeMask = 0;
    pso.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

    PipelineResource pipeline;
    if (!CheckHr(m_device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(&pipeline.pipelineState)),
                 "CreateGraphicsPipelineState"))
    {
        AE_LOG_ERROR(kLogCategory, "Pipeline '{}' could not be created; enable the debug layer for details",
                     desc.debugName);
        return {};
    }
    SetDebugName(pipeline.pipelineState.Get(), desc.debugName);
    switch (desc.topology)
    {
    case PrimitiveTopology::TriangleList:
        pipeline.topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        break;
    case PrimitiveTopology::TriangleStrip:
        pipeline.topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
        break;
    case PrimitiveTopology::LineList:
        pipeline.topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST;
        break;
    }
    return m_pipelines.Allocate(std::move(pipeline));
}

void D3D12Device::QueueRelease(PendingRelease release)
{
    // The frame being recorded (or the next one) signals m_lastSignaledValue + 1 when it completes.
    release.fenceValue = m_lastSignaledValue + 1;
    m_pendingReleases.push_back(std::move(release));
}

void D3D12Device::Destroy(BufferHandle handle)
{
    if (BufferResource* buffer = m_buffers.Get(handle))
    {
        PendingRelease release;
        release.object = buffer->resource;
        release.srv = buffer->srv;
        QueueRelease(std::move(release));
        m_buffers.Free(handle);
    }
}

void D3D12Device::Destroy(TextureHandle handle)
{
    if (TextureResource* texture = m_textures.Get(handle))
    {
        PendingRelease release;
        release.object = texture->resource;
        release.rtv = texture->rtv;
        release.dsv = texture->dsv;
        release.dsvReadOnly = texture->dsvReadOnly;
        release.srv = texture->srv;
        QueueRelease(std::move(release));
        m_textures.Free(handle);
    }
}

void D3D12Device::Destroy(PipelineHandle handle)
{
    if (PipelineResource* pipeline = m_pipelines.Get(handle))
    {
        PendingRelease release;
        release.object = pipeline->pipelineState;
        QueueRelease(std::move(release));
        m_pipelines.Free(handle);
    }
}

void D3D12Device::ProcessPendingReleases(u64 completedValue)
{
    usize kept = 0;
    for (usize i = 0; i < m_pendingReleases.size(); ++i)
    {
        PendingRelease& release = m_pendingReleases[i];
        if (release.fenceValue <= completedValue)
        {
            m_rtvHeap.Free(release.rtv);
            m_dsvHeap.Free(release.dsv);
            m_dsvHeap.Free(release.dsvReadOnly);
            m_resourceHeap.Free(release.srv);
            release.object.Reset();
        }
        else
        {
            if (kept != i)
            {
                m_pendingReleases[kept] = std::move(release);
            }
            ++kept;
        }
    }
    m_pendingReleases.resize(kept);
}

BindlessIndex D3D12Device::GetBindlessIndex(BufferHandle handle) const
{
    const BufferResource* buffer = m_buffers.Get(handle);
    return buffer && buffer->srv != kInvalidDescriptor ? buffer->srv : kInvalidBindlessIndex;
}

BindlessIndex D3D12Device::GetBindlessIndex(TextureHandle handle) const
{
    const TextureResource* texture = m_textures.Get(handle);
    return texture && texture->srv != kInvalidDescriptor ? texture->srv : kInvalidBindlessIndex;
}

const TextureDesc* D3D12Device::GetTextureDesc(TextureHandle handle) const
{
    const TextureResource* texture = m_textures.Get(handle);
    return texture ? &texture->desc : nullptr;
}

void* D3D12Device::GetMappedData(BufferHandle handle) const
{
    const BufferResource* buffer = m_buffers.Get(handle);
    return buffer ? buffer->mapped : nullptr;
}

std::unique_ptr<ISwapChain> D3D12Device::CreateSwapChain(const SwapChainDesc& desc)
{
    auto swapChain = std::make_unique<D3D12SwapChain>(*this);
    if (!swapChain->Initialize(desc))
    {
        return nullptr;
    }
    return swapChain;
}

// Frames ---------------------------------------------------------------------------------------------------

void D3D12Device::Signal(u64& outValue)
{
    ++m_lastSignaledValue;
    m_queue->Signal(m_fence.Get(), m_lastSignaledValue);
    outValue = m_lastSignaledValue;
}

void D3D12Device::WaitForFence(u64 value)
{
    if (value != 0 && m_fence->GetCompletedValue() < value)
    {
        m_fence->SetEventOnCompletion(value, m_fenceEvent);
        WaitForSingleObject(m_fenceEvent, INFINITE);
    }
}

void D3D12Device::WaitIdle()
{
    if (!m_queue || !m_fence)
    {
        return;
    }
    u64 value = 0;
    Signal(value);
    WaitForFence(value);
    ProcessPendingReleases(m_fence->GetCompletedValue());
}

ICommandList& D3D12Device::BeginFrame()
{
    AE_ASSERT_MSG(!m_inFrame, "BeginFrame called twice without EndFrame");
    m_frameSlot = static_cast<u32>(m_frameNumber % kMaxFramesInFlight);
    FrameContext& frame = m_frames[m_frameSlot];
    WaitForFence(frame.fenceValue);
    ProcessPendingReleases(m_fence->GetCompletedValue());

    frame.allocator->Reset();
    m_commandList->Begin(frame.allocator.Get());
    m_ringOffset = 0;
    m_inFrame = true;
    return *m_commandList;
}

void D3D12Device::EndFrame(ISwapChain* swapChain)
{
    AE_ASSERT_MSG(m_inFrame, "EndFrame called without BeginFrame");
    m_commandList->Close();
    ID3D12CommandList* lists[] = {m_commandList->GetNative()};
    m_queue->ExecuteCommandLists(1, lists);
    if (swapChain)
    {
        static_cast<D3D12SwapChain*>(swapChain)->Present();
    }
    Signal(m_frames[m_frameSlot].fenceValue);
    ++m_frameNumber;
    m_inFrame = false;
}

DynamicAllocation D3D12Device::AllocateDynamic(u32 sizeBytes, u32 alignment)
{
    AE_ASSERT_MSG(m_inFrame, "dynamic memory can only be allocated between BeginFrame and EndFrame");
    AE_ASSERT_MSG(alignment != 0 && (alignment & (alignment - 1u)) == 0, "alignment must be a power of two");
    const u64 offset = AlignUp(m_ringOffset, alignment);
    if (offset + sizeBytes > m_ringBytesPerFrame)
    {
        AE_LOG_ERROR(kLogCategory,
                     "Dynamic upload ring is full ({} bytes per frame); raise "
                     "DeviceDesc::dynamicMemoryPerFrame",
                     m_ringBytesPerFrame);
        return {};
    }
    m_ringOffset = static_cast<u32>(offset + sizeBytes);
    const u64 absolute = static_cast<u64>(m_frameSlot) * m_ringBytesPerFrame + offset;

    DynamicAllocation allocation;
    allocation.cpu = m_ringMapped + absolute;
    allocation.gpuAddress = m_ringGpuAddress + absolute;
    allocation.offset = static_cast<u32>(absolute);
    allocation.size = sizeBytes;
    allocation.bufferIndex = m_ringSrv;
    return allocation;
}

// Factory
// ----------------------------------------------------------------------------------------------------

} // namespace aether::rhi::d3d12

namespace aether::rhi
{

std::unique_ptr<IDevice> CreateDevice(const DeviceDesc& desc)
{
    auto device = std::make_unique<d3d12::D3D12Device>();
    if (!device->Initialize(desc))
    {
        return nullptr;
    }
    return device;
}

} // namespace aether::rhi
