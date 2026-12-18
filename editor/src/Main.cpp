// AetherEditor: the scene editor.
//
//   AetherEditor.exe [--project <folder>] [--scene <file>] [--reset-layout] [--warp] [--d3d-debug]
//   [--no-vsync]
//                    [--max-frames N]
//
//   --project <dir>  open this project (a folder with Assets/); otherwise the last one, else the sample
//   project
//   --scene <file>   open this scene at startup (otherwise the project's first scene, or a new scene)
//   --reset-layout   start with the default panel layout (Window > Reset Layout does the same while running)
#include <aether/platform/FileSystem.h>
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

    aether::editor::EditorAppDesc editorDesc;
    editorDesc.renderer.clearColor = {0.10f, 0.11f, 0.13f};
    aether::ApplyCommandLine(editorDesc.renderer, commandLine);
    if (const auto value = commandLine.GetValue("scene"))
    {
        editorDesc.scenePath = aether::fs::Path(std::string(*value));
    }
    if (const auto value = commandLine.GetValue("project"))
    {
        editorDesc.projectPath = aether::fs::Path(std::string(*value));
    }
    editorDesc.resetLayout = commandLine.HasFlag("reset-layout");

    aether::editor::EditorApp app(std::move(desc), std::move(editorDesc));
    return app.Run();
}
