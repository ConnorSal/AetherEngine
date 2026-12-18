#include "EditorApp.h"

int main(int argc, char** argv)
{
    aether::ApplicationDesc desc;
    desc.name = "AetherEditor";
    desc.window.title = "AetherEditor";
    desc.window.width = 1600;
    desc.window.height = 900;
    desc.window.maximized = true;
    desc.maxFps = 144;
    aether::ApplyCommandLine(desc, aether::CommandLine(argc, argv));

    aether::editor::EditorApp app(std::move(desc));
    return app.Run();
}
