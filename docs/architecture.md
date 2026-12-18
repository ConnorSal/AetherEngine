# AetherEngine architecture

This file records how the repository is organised and the conventions every module follows. Decisions that
come from the kickoff spec are marked **(spec)**; the rest were chosen in milestone 1 and can be revisited.

## Layers (spec)

Each layer calls only the layer below it.

1. **Core runtime (C++)**: platform layer, core utilities, job system, reflection and serialization, DX12 RHI
   and render graph.
2. **Engine systems (C++)**: scene and game objects, animator, VFX, lighting, 2D and 3D physics, audio,
   input, UI and canvases.
3. **C# scripting**: .NET 10 CoreCLR hosted through `nethost`/`hostfxr`.
4. **Editor (C++, Dear ImGui)**.

## Targets

| Target              | Folder              | Depends on                    | Milestone |
|---------------------|---------------------|-------------------------------|-----------|
| `Aether::Core`      | `engine/core`       | standard library only         | 1         |
| `Aether::Platform`  | `engine/platform`   | Core, SDL3 (private)          | 1         |
| `Aether::Runtime`   | `engine/runtime`    | Core, Platform                | 1         |
| `Aether::Engine`    | `engine/`           | umbrella over all engine libs | 1         |
| `AetherEditor`      | `editor/`           | Engine (+ Dear ImGui, M4)     | 1         |
| `HelloWindow`       | `samples/`          | Engine                        | 1         |
| `AetherTests`       | `tests/`            | Engine, doctest               | 1         |
| `AetherScripting`   | `scripting/`        | .NET 10 SDK (`dotnet build`)  | 1 (stub)  |

Modules planned for later milestones slot in as more `engine/<module>` libraries, each added with
`aether_add_module()`: `jobs`, `reflection`, `rhi` (DX12), `render`, `scene`, `assets`, `input`, `physics`,
`audio`, `animation`, `vfx`, `ui`, `scripting` (the native host). The rule stays the same: a module may only
link modules from a lower layer, and engine code never links editor code (spec: the player build leaves out
all editor code).

The editor, samples, scripting and tests are separate targets **(spec)**.

## Platform layer

`IPlatform` and `IWindow` (in `aether/platform/`) are the only way engine code touches the OS
**(spec: behind an interface)**. `CreatePlatform()` returns the SDL3 backend. SDL3 was picked for windows and
the event loop because the spec already uses SDL3 for keyboard, mouse and gamepad input (milestone 7), and SDL
input needs SDL-owned windows. SDL stays a private dependency of `Aether::Platform`; no SDL header leaks out.
`IWindow::GetNativeHandle()` returns the `HWND` the DX12 swap chain needs in milestone 2.

## Main loop

`aether::Application` owns the platform and main window. Each frame:

1. poll platform events (`OnEvent`, close requests, minimize and restore),
2. run `OnFixedUpdate(fixedDt)` zero or more times from an accumulator (60 Hz default; physics will live here),
3. `OnUpdate(dt)` with `dt` clamped to `maxFrameTime` (0.25 s),
4. `OnRender()`.

`FrameTiming::fixedAlpha` is the interpolation factor between fixed steps **(spec: fixed timestep with
interpolation)**. While minimized the loop sleeps in `WaitForEvents`. Until the renderer presents with
vsync, `ApplicationDesc::maxFps` keeps the loop from spinning a core.

## Logging

`AE_LOG_INFO("Category", "format {}", args...)` and friends (Trace, Debug, Info, Warn, Error, Fatal).

- `std::format` into a fixed 2 KB stack buffer: a log call never allocates **(spec: hot paths don't allocate)**.
- Thread-safe; sinks are called under one lock. Built-in sinks: console (coloured, plus the debugger output
  window on Windows), file (`bin/Logs/<App>.log`) and an in-memory ring buffer for the editor console.
- Trace and Debug compile out in Release (`AE_LOG_COMPILE_LEVEL`); the runtime level is set with
  `log::SetLevel` or `--log-level`.

## Asserts

`AE_ASSERT(cond)`, `AE_ASSERT_MSG(cond, fmt, args...)`, `AE_VERIFY(cond)` and `AE_UNREACHABLE()`. On in Debug
and Development (RelWithDebInfo), off in Release. A failure logs a Fatal message and breaks into the
debugger; tests swap the handler with `SetAssertHandler`.

## Math conventions

Own small math library in `aether/math/` (`Vec2`, `Vec3`, `Vec4`, `Quat`, `Mat4`), scalar for now (SIMD can
come later behind the same API).

- Right-handed, **+Y up, -Z forward**, +X right. This matches glTF, so imported meshes need no flips.
- Angles in radians. `Quat::FromEuler(pitch, yaw, roll)` applies roll, then pitch, then yaw.
- Column vectors: `v' = M * v`. Compose right to left: `world = parent * local`, `TRS = T * R * S`.
- Matrices are stored column-major, which is also HLSL's default packing, so constant buffers take them as is.
- Projections map depth to **[0, 1]** as D3D12 expects. Reverse-Z can be added in milestone 2 or 8.

## C++ conventions

- C++20, MSVC `/W4 /permissive- /WX`, `/utf-8`, conforming preprocessor.
- Namespace `aether` (sub-namespaces `aether::math`, `aether::fs`, `aether::editor`, and so on).
- `PascalCase` for types, functions and files; `camelCase` for locals and parameters; `m_` prefix for
  members; `k` prefix for constants; `AE_` prefix for macros.
- Public headers in `engine/<module>/include/aether/<module>/`, included as `<aether/<module>/X.h>`.
  Private headers next to the sources in `src/`.
- No exceptions or RTTI are relied on in engine code; failures return `bool`, `std::optional` or `nullptr` and
  log the reason.
- Never name a function `CreateWindow`, `GetMessage` or similar: `<Windows.h>` defines them as macros.
- Formatting is enforced with clang-format (`format` and `format-check` targets, and CI).

## Dependencies

vcpkg in manifest mode, pinned by the registry baseline in `vcpkg-configuration.json` (works with both a vcpkg clone and the copy bundled with Visual Studio), triplet `x64-windows` (dynamic CRT,
DLLs copied next to each executable after build). Current: SDL3, doctest. Planned, per the spec: Dear ImGui
(M4), cgltf, ufbx, stb (M6), Box2D v3, Jolt (M7), miniaudio (M7), and the .NET 10 `nethost` package (M5).

## Testing

doctest. `tests/` mirrors the engine folders (`tests/core`, `tests/platform`, ...). Each test case is its own
CTest entry, labelled by suite. `smoke.HelloWindow` runs the sample for 120 frames and is labelled `smoke`, so
CI can skip it with `--label-exclude smoke`.
