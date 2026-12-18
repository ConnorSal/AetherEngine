#include <aether/runtime/RendererCommandLine.h>

namespace aether
{

void ApplyCommandLine(render::RendererDesc& desc, const CommandLine& commandLine)
{
#if defined(AE_BUILD_DEBUG)
    desc.enableDebugLayer = true;
    desc.enableGpuValidation = true;
#endif
    if (commandLine.HasFlag("d3d-debug"))
    {
        desc.enableDebugLayer = true;
    }
    if (commandLine.HasFlag("no-d3d-debug"))
    {
        desc.enableDebugLayer = false;
        desc.enableGpuValidation = false;
    }
    if (commandLine.HasFlag("gpu-validation"))
    {
        desc.enableDebugLayer = true;
        desc.enableGpuValidation = true;
    }
    if (commandLine.HasFlag("no-gpu-validation"))
    {
        desc.enableGpuValidation = false;
    }
    if (commandLine.HasFlag("warp"))
    {
        desc.useWarp = true;
    }
    if (commandLine.HasFlag("no-vsync"))
    {
        desc.vsync = false;
    }
}

} // namespace aether
