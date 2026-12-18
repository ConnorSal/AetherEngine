# AetherEngine

A 2D and 3D game engine with a C++20 core, a Dear ImGui editor and C# scripting on .NET 10 CoreCLR.
Version 1 targets **Windows x64** with **DirectX 12**.

Status: **milestone 5** (C# scripting: .NET 10 CoreCLR hosted through nethost/hostfxr, the C# engine API,
script components whose public fields show in the Inspector, and hot reload), on top of the editor shell (4),
scenes saved as text (3), the DirectX 12 renderer (2) and the platform layer (1).
See [docs/architecture.md](docs/architecture.md) for the layout, the layering rules and the conventions, and
[docs/roadmap.md](docs/roadmap.md) for the milestones.

## Requirements

- Windows 10 or 11, x64
- A DirectX 12 GPU with shader model 6.6 support and a current driver (roughly any NVIDIA, AMD or Intel GPU
  from 2016 on). Without one, run any app with `--warp` to use the software rasterizer.
- Visual Studio 2026, or Visual Studio 2022 17.10 or newer. In the Visual Studio Installer, choose
  *Modify*, tick the **Desktop development with C++** workload, and make sure these are ticked under
  *Installation details* on the right:
  - MSVC build tools for x64/x86 (latest)
  - **Windows 11 SDK** (any recent version). Without it, builds fail with `rc ... no such file or directory`
    or `CMAKE_MT-NOTFOUND`.
  - C++ CMake tools for Windows (CMake and Ninja)
  - vcpkg package manager
  - C++ Clang tools for Windows (clang-format)

  After installing, close and reopen the Developer PowerShell so it picks up the new tools.
- [vcpkg](https://github.com/microsoft/vcpkg), with `VCPKG_ROOT` pointing at it. The Developer PowerShell sets
  it when Visual Studio's vcpkg component is installed (`echo $env:VCPKG_ROOT` to check). A standalone clone
  works too. The registry baseline is pinned in [vcpkg-configuration.json](vcpkg-configuration.json).
- The **.NET 10 SDK** (C# scripting). In any PowerShell: `winget install Microsoft.DotNet.SDK.10`, or the
  x64 installer from <https://dotnet.microsoft.com/download/dotnet/10.0>. Then open a new terminal and check
  with `dotnet --version` (it should print 10.0.something). To build without scripting, configure with
  `-DAETHER_BUILD_SCRIPTING=OFF`.

Dependencies (SDL3, doctest, the DirectX 12 headers, Agility SDK and shader compiler, and later the rest) are
declared in [vcpkg.json](vcpkg.json) and installed automatically on the first configure.

## Build and run

From an **x64** Developer PowerShell, in the repository root. The Developer PowerShell shortcut opens in
32-bit (x86) mode, which this project rejects, so switch it to x64 first (adjust `18` to `2022` for VS 2022):

```powershell
& "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64
cd <path to AetherEngine>
```

The "x64 Native Tools Command Prompt for VS" from the Start menu also works. Then:

```powershell
cmake --preset windows-dev          # configure (first run installs vcpkg packages, a few minutes)
cmake --build --preset windows-dev  # build
ctest --preset windows-dev          # run the unit tests and the window smoke test

.\build\windows-dev\bin\HelloScripts.exe    # sample: C# script components with hot reload (milestone 5)
.\build\windows-dev\bin\HelloScene.exe      # sample: a scene saved as text, loaded back and drawn (milestone 3)
.\build\windows-dev\bin\HelloRender.exe     # sample: lit 3D meshes and 2D sprites (milestone 2)
.\build\windows-dev\bin\HelloWindow.exe     # sample: window + main loop, logs FPS every second
.\build\windows-dev\bin\AetherEditor.exe    # the editor; press F1 inside for the controls
```

Or all three steps at once: `cmake --workflow --preset windows-dev`.

If a configure failed (for example before you installed a missing component), delete the build folder
before trying again: `Remove-Item -Recurse -Force build`.

| Preset            | Configuration  | Asserts | Use it for                            |
|-------------------|----------------|---------|---------------------------------------|
| `windows-debug`   | Debug          | on      | stepping through code                 |
| `windows-dev`     | RelWithDebInfo | on      | everyday work: fast, still debuggable |
| `windows-release` | Release        | off     | shipping builds and profiling         |
| `windows-vs2026`  | multi-config   | on      | generating a VS 2026 solution         |
| `windows-vs2022`  | multi-config   | on      | generating a VS 2022 solution         |

Visual Studio: *File > Open > Folder* on the repository and pick a preset from the toolbar.
VS Code: install the CMake Tools extension and pick a preset.

Useful switches for any app: `--max-frames N` (exit after N frames), `--log-level trace|debug|info|warn|error`.
Renderer switches: `--warp` (software rasterizer), `--no-vsync`, `--d3d-debug` and `--gpu-validation` (both on
by default in Debug builds; `--no-d3d-debug` turns them off).
Logs also go to `build/<preset>/bin/Logs/<AppName>.log`.

## Projects and assets

The editor works on a project: a folder with `Assets/` (your source files) and `Library/` (the import cache,
generated). It opens `samples/SampleProject` the first time; File > Open Project picks another folder (an
empty folder becomes a new project), and `AetherEditor.exe --project <folder>` opens one directly.

Copy glTF/GLB, FBX, PNG/JPG/TGA/HDR, WAV/OGG/MP3 or TTF/OTF files into `Assets/` (in Explorer, while the
editor runs): they are imported within a second and show up in the Assets panel. Each gets a `.meta` file
holding its GUID and import settings; commit both. Drag models into the Scene view, drop materials and
textures onto objects or onto fields in the Inspector. Edit a file (save a texture in your paint program) and
the scene updates without a restart.

## C# scripts

A script is a C# class derived from `AetherEngine.Script` with public fields and `OnCreate`, `OnUpdate(float dt)`
and `OnDestroy` overrides; see [scripting/README.md](scripting/README.md). The sample's scripts are in
`samples/hello_scripts/Scripts`. While HelloScripts or the editor runs, edit a script and rebuild it:

```powershell
dotnet build samples\hello_scripts\Scripts
```

The running program reloads the new code within a second and keeps the field values. The script project builds
into `build\windows-dev\bin\Scripts`; for another preset add
`-p:AetherBinDir=<full path of build\<preset>\bin\>`.

## Code style

`clang-format` with the repository's [.clang-format](.clang-format):

```powershell
cmake --build --preset windows-dev --target format        # reformat everything
cmake --build --preset windows-dev --target format-check  # what CI runs
```

## Repository layout

```
cmake/        CMake helpers (compiler flags, module and executable helpers, clang-format targets)
docs/         architecture, conventions, roadmap and the scene file format
engine/       C++ engine, one static library per layer
  core/       Aether::Core      types, asserts, logging, math, handles, allocators
  platform/   Aether::Platform  window, events, timing, file I/O (SDL3 backend behind interfaces)
  rhi/        Aether::Rhi       render hardware interface over Direct3D 12 (bindless, shader model 6.6)
  reflection/ Aether::Reflection type metadata, YAML-style text format, serializer
  render/     Aether::Render    render graph, renderer, HLSL shaders (render/shaders)
  runtime/    Aether::Runtime   Application and main loop
  scene/      Aether::Scene     game objects, transform hierarchy, components, scene files
  scenerender/ Aether::SceneRender draws scenes with the renderer
  scripting/  Aether::Scripting the CoreCLR host (nethost/hostfxr), binding layer, script components, hot reload
  jobs/       Aether::Jobs      job system (worker threads, dependencies, ParallelFor)
  assets/     Aether::Assets    asset GUIDs, importers, the import cache and the asset database
editor/       the editor: core/ (undo, selection, gizmo maths; no UI), src/ (Dear ImGui panels), shaders/
scripting/    C# engine API (AetherEngine.Scripting) and Aether.Scripts.props for script projects
samples/      sample applications (HelloWindow, HelloRender, HelloScene, HelloScripts with its C# scripts) and
              SampleProject (the editor's sample project: models, textures, audio, a font, a demo scene)
tests/        doctest unit tests for the engine modules and the editor
```
