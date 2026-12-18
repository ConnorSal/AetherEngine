#include <aether/core/Assert.h>

#include "D3D12Device.h"

#include <algorithm>

namespace aether::rhi::d3d12
{

D3D12SwapChain::D3D12SwapChain(D3D12Device& device)
    : m_device(device)
{
}

D3D12SwapChain::~D3D12SwapChain()
{
    if (m_swapChain)
    {
        m_device.WaitIdle();
        ReleaseBackBuffers();
    }
}

bool D3D12SwapChain::Initialize(const SwapChainDesc& desc)
{
    if (!desc.nativeWindow)
    {
        AE_LOG_ERROR(kLogCategory, "CreateSwapChain: the window has no native handle");
        return false;
    }
    if (desc.format != Format::R8G8B8A8_UNORM && desc.format != Format::B8G8R8A8_UNORM &&
        desc.format != Format::R16G16B16A16_FLOAT)
    {
        AE_LOG_ERROR(kLogCategory,
                     "CreateSwapChain: unsupported format {} (flip-model swap chains take "
                     "R8G8B8A8_UNORM, B8G8R8A8_UNORM or R16G16B16A16_FLOAT)",
                     GetFormatInfo(desc.format).name);
        return false;
    }

    BOOL allowTearing = FALSE;
    ComPtr<IDXGIFactory5> factory5;
    if (SUCCEEDED(m_device.GetFactory()->QueryInterface(IID_PPV_ARGS(&factory5))) &&
        SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing,
                                                sizeof(allowTearing))))
    {
        m_tearingSupported = allowTearing == TRUE;
    }

    m_width = std::max(desc.width, 1u);
    m_height = std::max(desc.height, 1u);
    m_bufferCount = std::clamp(desc.bufferCount, 2u, 4u);
    m_format = desc.format;
    m_vsync = desc.vsync;

    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = m_width;
    scDesc.Height = m_height;
    scDesc.Format = ToDxgiFormat(m_format);
    scDesc.Stereo = FALSE;
    scDesc.SampleDesc = {1, 0};
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = m_bufferCount;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    scDesc.Flags = m_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;

    const HWND hwnd = static_cast<HWND>(desc.nativeWindow);
    ComPtr<IDXGISwapChain1> swapChain1;
    if (!CheckHr(m_device.GetFactory()->CreateSwapChainForHwnd(m_device.GetQueue(), hwnd, &scDesc, nullptr,
                                                               nullptr, &swapChain1),
                 "CreateSwapChainForHwnd") ||
        !CheckHr(swapChain1.As(&m_swapChain), "IDXGISwapChain3"))
    {
        return false;
    }
    // SDL owns the window and its fullscreen handling.
    m_device.GetFactory()->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    AE_LOG_INFO(kLogCategory, "Swap chain {}x{}, {} buffers, vsync {}", m_width, m_height, m_bufferCount,
                m_vsync ? "on" : "off");
    return AcquireBackBuffers();
}

bool D3D12SwapChain::AcquireBackBuffers()
{
    m_backBuffers.clear();
    for (u32 i = 0; i < m_bufferCount; ++i)
    {
        ComPtr<ID3D12Resource> buffer;
        if (!CheckHr(m_swapChain->GetBuffer(i, IID_PPV_ARGS(&buffer)), "IDXGISwapChain::GetBuffer"))
        {
            return false;
        }
        SetDebugName(buffer.Get(), "Back buffer");
        TextureDesc desc;
        desc.width = m_width;
        desc.height = m_height;
        desc.format = m_format;
        desc.usage = TextureUsage::RenderTarget;
        const TextureHandle handle =
            m_device.RegisterExternalTexture(std::move(buffer), desc, ResourceState::Present);
        if (!handle)
        {
            return false;
        }
        m_backBuffers.push_back(handle);
    }
    return true;
}

void D3D12SwapChain::ReleaseBackBuffers()
{
    for (const TextureHandle handle : m_backBuffers)
    {
        m_device.DestroyImmediately(handle);
    }
    m_backBuffers.clear();
}

TextureHandle D3D12SwapChain::GetCurrentBackBuffer() const
{
    if (m_backBuffers.empty())
    {
        return {};
    }
    return m_backBuffers[m_swapChain->GetCurrentBackBufferIndex()];
}

bool D3D12SwapChain::Resize(u32 width, u32 height)
{
    if (width == 0 || height == 0 || (width == m_width && height == m_height))
    {
        return true;
    }
    m_device.WaitIdle();
    ReleaseBackBuffers();
    if (!CheckHr(m_swapChain->ResizeBuffers(m_bufferCount, width, height, ToDxgiFormat(m_format),
                                            m_tearingSupported ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0),
                 "ResizeBuffers"))
    {
        return false;
    }
    m_width = width;
    m_height = height;
    AE_LOG_DEBUG(kLogCategory, "Swap chain resized to {}x{}", width, height);
    return AcquireBackBuffers();
}

void D3D12SwapChain::Present()
{
    const UINT syncInterval = m_vsync ? 1 : 0;
    const UINT flags = (!m_vsync && m_tearingSupported) ? DXGI_PRESENT_ALLOW_TEARING : 0;
    const HRESULT hr = m_swapChain->Present(syncInterval, flags);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
    {
        AE_LOG_FATAL(kLogCategory, "The GPU device was removed (HRESULT 0x{:08X}, reason 0x{:08X})",
                     static_cast<u32>(hr), static_cast<u32>(m_device.GetNative()->GetDeviceRemovedReason()));
    }
    else if (FAILED(hr))
    {
        AE_LOG_ERROR(kLogCategory, "Present failed (HRESULT 0x{:08X})", static_cast<u32>(hr));
    }
}

} // namespace aether::rhi::d3d12
