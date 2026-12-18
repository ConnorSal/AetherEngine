#pragma once

#include <aether/render/Renderer.h>
#include <aether/runtime/CommandLine.h>

namespace aether
{

// Renderer switches shared by every application:
//   --warp             software rasterizer instead of the GPU
//   --d3d-debug        D3D12 debug layer (on by default in Debug builds; --no-d3d-debug turns it off)
//   --gpu-validation   GPU-based validation, slow (on by default in Debug builds; --no-gpu-validation)
//   --no-vsync         present as fast as possible
void ApplyCommandLine(render::RendererDesc& desc, const CommandLine& commandLine);

} // namespace aether
