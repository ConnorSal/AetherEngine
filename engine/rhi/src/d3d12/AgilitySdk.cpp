// Compiled into every executable that links Aether::Rhi (see aether_add_executable in
// cmake/AetherTargets.cmake). These exports tell the D3D12 loader to use the Agility SDK runtime copied to
// <exe folder>/D3D12/, which gives shader model 6.6 and the newest debug layer on any Windows 10/11 version
// that supports the Agility SDK.
#include <d3d12.h>

extern "C"
{
    __declspec(dllexport) extern const UINT D3D12SDKVersion = D3D12_SDK_VERSION;
    __declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}
