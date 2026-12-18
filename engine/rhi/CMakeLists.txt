# Aether::Rhi - the render hardware interface over Direct3D 12. D3D12 and DXGI stay private to this module:
# the public headers only use engine types.
find_package(directx-headers CONFIG REQUIRED)
find_package(directx12-agility CONFIG REQUIRED)

aether_add_module(Rhi
    SOURCES
        include/aether/rhi/Device.h
        include/aether/rhi/RhiTypes.h
        src/RhiTypes.cpp
        src/d3d12/D3D12CommandList.cpp
        src/d3d12/D3D12Common.cpp
        src/d3d12/D3D12Common.h
        src/d3d12/D3D12Device.cpp
        src/d3d12/D3D12Device.h
        src/d3d12/D3D12SwapChain.cpp
    PUBLIC_DEPS
        Aether::Core
    PRIVATE_DEPS
        Microsoft::DirectX-Headers
        Microsoft::DirectX-Guids
        d3d12
        dxgi)

# The Agility SDK runtime (D3D12Core.dll) and its debug layer (d3d12SDKLayers.dll) are copied into a D3D12\
# folder next to every executable that links Aether::Rhi. The device loads them at run time through
# ID3D12SDKConfiguration1 and falls back to the OS runtime where Windows refuses them.
get_target_property(_aether_d3d12_core Microsoft::DirectX12-Core IMPORTED_LOCATION_RELEASE)
get_target_property(_aether_d3d12_layers Microsoft::DirectX12-Layers IMPORTED_LOCATION_DEBUG)
add_custom_target(AetherD3D12Runtime ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${AETHER_BIN_DIR}/D3D12"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_aether_d3d12_core}" "${_aether_d3d12_layers}"
            "${AETHER_BIN_DIR}/D3D12"
    COMMENT "Copying the D3D12 Agility SDK runtime to ${AETHER_BIN_DIR}/D3D12"
    VERBATIM)
set_target_properties(AetherD3D12Runtime PROPERTIES FOLDER "Engine")
