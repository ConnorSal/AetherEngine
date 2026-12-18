#include <aether/runtime/RendererCommandLine.h>

#include "EditorApp.h"

int main(int argc, char** argv)
{
    const aether::CommandLine commandLine(argc, argv);

    aether::ApplicationDesc desc;
    desc.name = "AetherEditor";
    desc.window.title = "AetherEditor";
    desc.window.width = 1600;
    desc.window.height = 900;
    desc.window.maximized = true;
    desc.maxFps = 0; // vsync paces the loop
    aether::ApplyCommandLine(desc, commandLine);

    aether::render::RendererDesc rendererDesc;
    rendererDesc.clearColor = {0.10f, 0.11f, 0.13f};
    aether::ApplyCommandLine(rendererDesc, commandLine);

    aether::editor::EditorApp app(std::move(desc), std::move(rendererDesc));
    return app.Run();
}
