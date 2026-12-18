#include <aether/runtime/RendererCommandLine.h>

#include <doctest/doctest.h>

using namespace aether;

TEST_SUITE("CommandLine")
{
    TEST_CASE("Renderer switches")
    {
        const char* argv[] = {"app.exe", "--warp", "--no-vsync", "--gpu-validation"};
        render::RendererDesc desc;
        ApplyCommandLine(desc, CommandLine(4, argv));
        CHECK(desc.useWarp);
        CHECK_FALSE(desc.vsync);
        CHECK(desc.enableDebugLayer);
        CHECK(desc.enableGpuValidation);
    }

    TEST_CASE("Debug layer can be switched off")
    {
        const char* argv[] = {"app.exe", "--no-d3d-debug"};
        render::RendererDesc desc;
        ApplyCommandLine(desc, CommandLine(2, argv));
        CHECK_FALSE(desc.enableDebugLayer);
        CHECK_FALSE(desc.enableGpuValidation);
        CHECK(desc.vsync);
    }
}
