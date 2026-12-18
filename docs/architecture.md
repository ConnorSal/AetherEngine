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
| `Aether::Rhi`       | `engine/rhi`        | Core, D3D12 (private)         | 2         |
| `Aether::Render`    | `engine/render`     | Core, Platform, Rhi           | 2         |
| `Aether::Reflection`| `engine/reflection` | Core                          | 3         |
| `Aether::Runtime`   | `engine/runtime`    | Core, Platform, Render        | 1         |
| `Aether::Scene`     | `engine/scene`      | Core, Platform, Reflection    | 3         |
| `Aether::Jobs`      | `engine/jobs`       | Core                          | 6         |
| `Aether::Assets`    | `engine/assets`     | Core, Platform, Reflection, Jobs; cgltf, ufbx, stb, miniaudio, xxHash, DirectXTex (private) | 6 |
| `Aether::SceneRender`| `engine/scenerender`| Scene, Render, Assets        | 3         |
| `Aether::Scripting` | `engine/scripting`  | Scene, nethost (private)      | 5         |
| `HelloScripts`      | `samples/`          | Engine, C# scripts            | 5         |
| `HelloScene`        | `samples/`          | Engine                        | 3         |
| `HelloRender`       | `samples/`          | Engine                        | 2         |
| `Aether::Engine`    | `engine/`           | umbrella over all engine libs | 1         |
| `Aether::EditorCore`| `editor/core`       | Scene, Assets, Platform       | 4         |
| `Aether::EditorLib` | `editor/src`        | EditorCore, Engine, Dear ImGui| 4         |
| `AetherEditor`      | `editor/`           | EditorLib                     | 1         |
| `HelloWindow`       | `samples/`          | Engine                        | 1         |
| `AetherTests`       | `tests/`            | Engine, doctest               | 1         |
| `AetherScriptingApi`| `scripting/`        | .NET 10 SDK (`dotnet build`)  | 5         |

Modules planned for later milestones slot in as more `engine/<module>` libraries, each added with
`aether_add_module()`: `input`, `physics`,
`audio`, `animation`, `vfx`, `ui`. The rule stays the same: a module may only
link modules from a lower layer, and engine code never links editor code (spec: the player build leaves out
all editor code).

The editor, samples, scripting and tests are separate targets **(spec)**.

## Platform layer

`IPlatform` and `IWindow` (in `aether/platform/`) are the only way engine code touches the OS
**(spec: behind an interface)**. `CreatePlatform()` returns the SDL3 backend. SDL3 was picked for windows and
the event loop because the spec already uses SDL3 for keyboard, mouse and gamepad input (milestone 7), and SDL
input needs SDL-owned windows. SDL stays a private dependency of `Aether::Platform`; no SDL header leaks out.
`IWindow::GetNativeHandle()` returns the `HWND` the DX12 swap chain is created on.

Input events (`aether/platform/Event.h`) carry keys by scan code (`Key`, so WASD stays put on every layout),
modifiers, mouse buttons, wheel and text input, with mouse positions in drawable pixels from the top-left.
`IWindow` also sets the mouse cursor, mouse capture and text input mode; `IPlatform::ShowFileDialog` opens a
native open or save dialog and answers through a callback (possibly on another thread).

## Main loop

`aether::Application` owns the platform and main window. Each frame:

1. poll platform events (`OnEvent`, close requests, minimize and restore),
2. run `OnFixedUpdate(fixedDt)` zero or more times from an accumulator (60 Hz default; physics will live here),
3. `OnUpdate(dt)` with `dt` clamped to `maxFrameTime` (0.25 s),
4. `OnRender()`.

`FrameTiming::fixedAlpha` is the interpolation factor between fixed steps **(spec: fixed timestep with
interpolation)**. While minimized the loop sleeps in `WaitForEvents`. Apps that render present with vsync,
which paces the loop; `ApplicationDesc::maxFps` is only for apps that draw nothing (HelloWindow).

## RHI (Direct3D 12)

`aether::rhi` in `engine/rhi`. The public headers (`Device.h`, `RhiTypes.h`) use engine types only; D3D12 and
DXGI headers stay in `src/d3d12`.

- `IDevice` owns the adapter, the direct queue, the descriptor heaps and every resource. Resources are
  generation-checked handles (`BufferHandle`, `TextureHandle`, `PipelineHandle`, see `aether/core/Handle.h`).
  `Destroy` is deferred until the GPU has finished the frames that could still use the resource.
- Frames: `BeginFrame()` waits for the frame slot from two frames ago (`kMaxFramesInFlight` = 2) and returns
  the `ICommandList`; `EndFrame(swapChain)` submits and presents.
- **Bindless**: one root signature for every pipeline. b0 = 16 dwords of push constants, b1 and b2 = root
  constant buffers, s0..s3 = static samplers (linear/point x wrap/clamp). Every buffer and texture view lives
  in one shader-visible heap and shaders reach it with `ResourceDescriptorHeap[index]` (shader model 6.6).
  There are no input layouts: vertex shaders pull vertices from structured buffers.
- Dynamic data (per-draw constants, sprite instances) comes from a per-frame upload ring
  (`SetDynamicConstants`, `AllocateDynamic`), so a frame allocates no GPU memory.
- The device tracks each texture's state; `TextureBarrier(texture, state)` only emits a transition when the
  state changes. Buffers rely on D3D12's implicit promotion and decay.
- Requirements: feature level 12_0, shader model 6.6 and resource binding tier 3 (any DX12 GPU from about
  2016 on, with a current driver). The D3D12 **Agility SDK** runtime is copied to `<exe>/D3D12/` and loaded at run
  time through `ID3D12SDKConfiguration1::CreateDeviceFactory`, so the same runtime and debug layer are used on
  every Windows version that accepts it; elsewhere (Windows Server, old Windows 10) the OS runtime is used. `--warp` selects the software rasterizer.
- Debug layer and GPU-based validation are on by default in Debug builds (`--d3d-debug`, `--gpu-validation`,
  `--no-d3d-debug` override). Validation messages are forwarded to the log under the `D3D12` category.

## Shaders

HLSL in `engine/render/shaders`, compiled at build time by `dxc` (vcpkg `directx-dxc`) with HLSL 2021 and
shader model 6.6, warnings as errors. Each `<Name>.hlsl` has `VSMain` and `PSMain` and becomes
`<exe>/shaders/<Name>.vs.cso` and `<Name>.ps.cso` (`aether_add_shaders` in `cmake/AetherShaders.cmake`).
Debug builds embed debug info for PIX and RenderDoc. `Common.hlsli` declares the root signature's samplers.
C++ mirrors of shader structs sit next to their use in `Renderer.cpp` with `static_assert`ed sizes.

## Render graph

`aether::render::RenderGraph`, rebuilt every frame:

1. Declare textures: `CreateTexture` (transient, lives only this frame) or `ImportTexture` (a back buffer or
   any persistent texture, with its state at frame start and the state it must end in).
2. `AddPass(name, setup, execute)`: `setup` declares accesses (`WriteColor`, `WriteDepth`, `ReadDepth`,
   `ReadTexture`, `CopyFrom`, `CopyTo`, `SetSideEffect`); `execute` records commands later.
3. `Compile()`: culls passes whose output nobody reads (passes writing an imported texture or with a side
   effect are roots), derives each transient's usage flags and lifetime, lets transients with identical
   descriptions and non-overlapping lifetimes share one physical texture, and computes every state transition.
4. `Execute()`: takes physical textures from the `TransientTexturePool` (kept across frames, freed after a few
   idle frames), and for each live pass issues its barriers, begins a render pass for its attachments
   (clearing with the texture's clear value), runs `execute` and ends the pass. Imported textures finish in
   their final state.

Passes run in declaration order. Pass callbacks are stored in a per-frame `LinearAllocator`, and the graph
keeps its vectors between frames, so a steady frame does not allocate.

## Renderer

`aether::render::Renderer` is the one pipeline for 2D and 3D **(spec)**. Submit with `DrawMesh(mesh, world,
material)` and `DrawSprite(sprite)`, then `RenderFrame()` builds the graph:

- **Scene**: opaque meshes into an `R16G16B16A16_FLOAT` HDR target with a `D32_FLOAT` depth buffer.
  Metallic-roughness PBR (GGX, height-correlated Smith, Schlick), one directional light plus flat ambient.
  Lighting proper (point and spot lights, shadows, clustered shading, IBL, bloom) is milestone 8.
- **Sprites**: one instanced draw for all sprites, sorted by layer; each instance carries its own bindless
  texture index, so texture changes never split the batch. Default camera: pixels, origin bottom-left, +Y up.
- **Tonemap**: exposure, Khronos PBR Neutral (keeps colours below about 0.8 unchanged, so sprite and UI
  colours look as authored), sRGB encode into the `R8G8B8A8_UNORM` back buffer.

Without a window the renderer draws into an offscreen target; `ReadbackOutput()` returns its pixels (GPU tests).

For the editor, `SetViewTarget(texture)` sends the tonemapped scene into a texture (the Scene view) instead of
the back buffer, and `SetOverlay(IRenderOverlay*)` adds a final **Overlay** pass that draws into the back buffer
after everything else (the ImGui user interface).
Meshes are generated procedurally (`MakeCube`, `MakeSphere`, `MakePlane`) until the glTF importer (M6).

## Reflection

`aether::refl` in `engine/reflection`. Type metadata is plain data: a `TypeInfo` is a name, a size, a version
and a list of `FieldInfo`s (name, byte offset, kind, flags such as `Color`, `NoSerialize`, a range and a
tooltip), plus function pointers to construct, destroy and copy an instance. Field kinds: bool, i32, u32,
f32, string, Vec2/3/4, Quat, enum, `AssetRef`, `Entity` (a game object reference), nested struct, and
`std::vector` of any of these.

- A C++ type names itself with `AE_REFLECT_TYPE(Name)` and registers its fields with the builder:
  `registry.Struct<Light>().Field("color", &Light::color).Color()`. Registration is explicit, at startup;
  nothing is registered by static constructors.
- **Type IDs are FNV-1a 64 of the type name**, the same in every run and every language. The C# layer
  (milestone 5) registers script types at run time with `TypeRegistry::Register` (`TypeOrigin::Managed`),
  and script components keep their public fields in a native buffer laid out by that `TypeInfo`, so the
  serializer and the Inspector handle C++ and C# types with the same code. Nothing is ever called by name
  through reflection **(spec)**: reflection describes data only.
- `DataNode` is a format-neutral tree (scalars, sequences, insertion-ordered maps, each with its source line).
  `Serialize.h` turns reflected objects into DataNodes and back; `Yaml.h` turns DataNodes into text and back.
- Reading is forgiving: missing fields keep defaults, unknown fields and bad values become warnings.
  Types bump `TypeInfo::version` and supply `upgrade` when their saved layout changes.

## Scene and game objects

`aether::Scene` in `engine/scene` **(spec: one object model)**.

- A game object is an `Entity`, a generation-checked handle (stale handles are detected), with a name, a
  **stable `EntityId`** (random 64 bits, saved in files) and a Transform. Every game object has a Transform.
- **Hierarchy**: ordered child lists (first child, next and previous sibling) in each object's record, root
  objects in the same kind of list. `SetParent` refuses cycles and by default keeps the world position.
  `UpdateWorldTransforms()` computes every world matrix in one pre-order walk with no allocation;
  `ComputeWorldMatrix()` gives a current matrix for one object between updates.
- **Components in packed arrays** **(spec)**: one `ComponentPool<T>` per type, a sparse set: components in a
  contiguous array with their entities beside it, a sparse array by entity slot for O(1) lookup,
  swap-and-pop removal. `scene.Each<T>(fn)` iterates linearly. Pools are reached in O(1) through a dense
  per-type index; type-erased access by `TypeId` (`AddComponent`, `FindPool`) serves the serializer, and
  later the Inspector and scripting.
- `ComponentRegistry` lists the component types and a pool factory for each, so files can create components
  by type name. Game code registers its own components the same way (`HelloScene` registers `Spin`).
- Built-in components so far: Transform, Camera, MeshRenderer, SpriteRenderer, Light. The rest of the spec's
  list arrives with its systems.
- Components a file names but this program doesn't know (a script assembly that isn't loaded) are kept as
  DataNodes and written back on save, so nothing is lost.
- Scene files: see [scene-format.md](scene-format.md). `SaveSceneToFile` writes through a temporary file.

`SceneRenderer` (`engine/scenerender`) sits above both the scene and the renderer: it takes the
highest-priority Camera, the first directional Light, every MeshRenderer and SpriteRenderer, resolves their
`AssetRef`s through names the application registered (`builtin/Cube`, `builtin/Sphere`, `builtin/Plane` built
in; real asset GUIDs in milestone 6) and submits them.

## Jobs

`jobs::JobSystem` (`engine/jobs`): a pool of worker threads (one per core, minus the main thread). `Schedule`
takes a function and the jobs it must wait for and returns a handle; `Wait` runs other queued jobs while it
waits, so jobs may wait on jobs without deadlocking; `ParallelFor` splits a range into chunks. `Default()` is
the process-wide pool. Asset imports run on it, and so does block compression (in strips of rows).

## Assets

`engine/assets` is the asset pipeline **(spec: every asset gets a stable GUID, the import cache is
content-addressed, a file watcher re-imports changed files)**.

- **Projects.** A project is a folder with `Assets/` (the source files, kept in Git) and `Library/` (generated,
  ignored by the project's `.gitignore`). `samples/SampleProject` is one.
- **GUIDs.** Each source file gets `<file>.meta` (YAML) with a random 128-bit `guid`, its `importer` and its
  import `settings`. Assets inside a file (a model's meshes and materials, a font's atlas) get
  `AssetGuid::Derive(file GUID, name)`, so they are stable too. Renaming or moving a file in the editor moves
  its `.meta`; a file moved outside the editor without its `.meta` keeps its GUID when its contents match a file
  that disappeared in the same scan. A copied `.meta` (two files, one GUID) gets a new GUID with a warning.
- **Importers** (`IAssetImporter`, `ImporterRegistry`) turn a source file into artifacts (`AssetData.h`: plain
  structs with a small binary encoding): `Texture` (PNG, JPG, TGA, BMP, HDR via stb_image; mips via
  stb_image_resize2; BC7 for colour, BC5 for normal maps, BC4 for single channels, BC6H for HDR, compressed by
  DirectXTex on the job system; uncompressed RGBA8/R8/RGBA16F on request), `Gltf` (cgltf: meshes, PBR
  materials, embedded and external textures, the node hierarchy), `Fbx` (ufbx, converted to metres and +Y up),
  `Font` (TTF/OTF to a single-channel signed distance field atlas with glyph metrics and kerning), `Audio` (WAV,
  OGG, MP3, FLAC: probed with miniaudio and stored encoded, decoded at playback in milestone 7) and `Scene`.
  Settings types are reflected, so the Inspector edits them. ufbx is not in vcpkg: `cmake/AetherUfbx.cmake`
  downloads its two files (pinned by tag and SHA-256) at configure time.
- **Cache.** `Library/ImportCache/<xx>/<key>.bin` holds the artifacts of one import. The key is an XXH3-128
  hash of the importer name and version, the file's GUID, its settings, its bytes, the GUIDs of the assets it
  refers to and the hashes of files it reads (a glTF's `.bin`). Same inputs, same key: switching branches back
  and forth or reverting a change imports nothing. `Library/AssetIndex.yaml` remembers what each file was
  imported from, so a restart does not hash every file again.
- **AssetDatabase** scans the project, queues imports on the job system and applies their results on the main
  thread in `Update()`, which also polls the files (twice in a row the same size and time before a change is
  imported, so half-written files are not read). It implements `IAssetProvider`: `LoadArtifact(guid)`,
  `GetArtifactVersion(guid)` (bumped on every re-import) and `GetAssetType(guid)`.
- **Drawing.** `SceneRenderer` resolves each `AssetRef` from what the application registered (the built-in
  meshes) and then from the provider, loading GPU meshes and textures on first use and again when the
  artifact version changes: that is the hot reload.

## C# scripting

**(spec)** .NET 10 CoreCLR hosted through `nethost`/`hostfxr`, a binding layer of function pointers both ways,
script components with an explicit lifecycle, hot reload with one collectible `AssemblyLoadContext` per script
assembly, scripts built with `dotnet build`. Native side: `engine/scripting` (`ScriptEngine`); managed side:
`scripting/AetherEngine.Scripting`.

- **Hosting** (`DotNetHost`): nethost's `get_hostfxr_path` finds the installed .NET, then
  `hostfxr_initialize_for_runtime_config` starts CoreCLR from `bin/managed/AetherEngine.Scripting.runtimeconfig.json`
  (framework-dependent, .NET 10). The `load_assembly` delegate puts the engine API in the default load context and
  `get_function_pointer` returns its one bootstrap, `AetherEngine.Interop.Host.Initialize`. nethost comes from the
  SDK's own app host pack (`packs/Microsoft.NETCore.App.Host.win-x64`), found by `cmake/AetherDotNet.cmake`, and
  `nethost.dll` is copied next to each executable. The runtime starts once per process and is never stopped.
- **Binding layer** (`engine/scripting/src/Interop.h`, mirrored in `Interop/NativeApi.cs`): `Initialize` swaps two
  tables of plain C function pointers. `NativeApi` (engine for C#): logging, game objects, Transform and component
  access, strings and lists inside component data, script type registration, and the offsets of engine structs C#
  reads in place. `ManagedApi` (C# `[UnmanagedCallersOnly]` methods for the engine): load and unload assemblies,
  create, destroy and sync instances, update. Both sides check the struct sizes. Strings cross as UTF-8 pointer
  and length; managed entry points catch every exception.
- **Script types**: loading an assembly registers each class derived from `Script` as a component type named by
  its full C# name. Its public fields go to `NativeApi.registerScriptType`, which lays them out with
  `refl::MakeDynamicType` (`aether/reflection/DynamicType.h`: native storage per field kind, generic construct,
  copy and destroy, defaults copied from `TypeInfo::userData`), registers the `TypeInfo` (`TypeOrigin::Managed`)
  and a component type whose pool is a `DynamicComponentPool`. So scene files, the Inspector, undo and
  multi-object editing treat script fields exactly like C++ fields. C# writes the defaults (from a new instance)
  into the defaults buffer. Reflection describes data only; the lifecycle is never called by name.
- **Instances**: while `SetRunning(true)`, `Update` gives every script component in the scene a C# object
  (fields read from the component, then `OnCreate`), calls `OnUpdate(dt)` on all of them in one transition into
  C# (a plain loop: no allocation), and destroys instances whose component or object is gone (`OnDestroy`, at the
  next Update). The C# fields are the live values while running; `SyncInstancesToComponents` writes them back
  (before saving and before a reload). An exception in `OnUpdate` is logged and pauses that script until the next
  reload. The editor loads script types but does not run them yet (Play mode is milestone 10).
- **Hot reload**: `Update` polls the scripts folder (`bin/Scripts/*.dll`) and reloads once a change has settled.
  Images are read into memory first (the DLL is never locked, so `dotnet build` can overwrite it). Then:
  instances sync and get `OnDestroy`; every script component is serialized into its object's "unknown
  components" and the pools are emptied; every load context is unloaded and the collector runs until they are
  gone (a context that stays alive is reported); the new images load, each into its own collectible
  `AssemblyLoadContext`, dependencies first; components are restored from the kept data, so values survive,
  removed fields are dropped with one warning and new fields get their defaults. Components of scripts that no
  longer exist stay as data and are saved as they were. Type IDs, component indices and `TypeInfo` addresses stay
  the same across reloads.
- **Thread awareness**: scene functions check they are on the main thread (C# throws
  `InvalidOperationException`, the engine logs and refuses); logging is allowed from any thread.

## Editor

Three layers, so the player build (and engine code) never links editor code **(spec)**:

- `editor/core` (`Aether::EditorCore`): everything that needs no user interface, tested on every platform.
  `UndoStack` of `ICommand`s; commands for create, delete, duplicate, re-parent, rename, add and remove
  components, component edits and scene settings. Commands refer to game objects by stable `EntityId` and
  keep their state as `DataNode` snapshots made by the reflection serializer, so undoing a delete brings back
  the same IDs, components and references from other objects. A drag or a typed edit is merged into one step.
  Also `Selection` (ordered IDs, the last is primary), `SceneDocument` (scene, undo stack, selection, file,
  dirty state), the editor camera, ray and picking maths and the transform gizmo.
- `editor/src` (`Aether::EditorLib`): the Dear ImGui backends (`ImGuiRenderer`, `ImGuiPlatform`), `Editor`
  (menus, shortcuts, docking layout, file actions) and the panels. ImGui texture IDs are bindless indices + 1,
  so any engine texture can be shown with `ImGui::Image`.
- Assets (M6): `editor/core/AssetTools.h` lists folders and assets for the Assets panel, the choices for asset
  fields, and turns a model into game objects (`InstantiateModel`); the Assets panel (`AssetBrowserPanel`) shows
  tiles with texture thumbnails and drags assets (payload `AE_ASSET`, one `AssetGuid`) into the Scene view,
  the Hierarchy and asset fields. Selecting an asset shows its import settings in the Inspector (Apply writes
  the `.meta` and re-imports).
- `AetherEditor`: `EditorApp` wires the renderer, ImGui, the script engine, the project's `AssetDatabase` and
  the editor into the main loop. It opens `--project <folder>`, else the last project (`AetherEditor.project`
  next to the executable), else `samples/SampleProject`, and starts in the project's first scene.
  Script components appear in Add Component under their class name; the Scripts menu (Ctrl+R) reloads them. The panel layout
  is kept in `AetherEditor.ini` next to the executable.

The gizmo is our own code (`editor/core/Gizmo.h`) rather than ImGuizmo: it draws through ImGui draw lists but
its maths is testable without ImGui, and it does not pin the ImGui version.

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
DLLs copied next to each executable after build). The .NET 10 SDK is not a vcpkg package: CMake finds `dotnet`
and takes nethost from the SDK. Current: SDL3, doctest, DirectX-Headers, the D3D12 Agility
SDK (`directx12-agility`) and DXC (`directx-dxc`, build-time only). Dear ImGui (`imgui[docking-experimental]`, M4).
M6: cgltf, stb, miniaudio (decoding only, for now), xxHash, DirectXTex (vcpkg) and ufbx (downloaded by
`cmake/AetherUfbx.cmake`). Planned, per the spec: Box2D v3, Jolt (M7).

## Testing

doctest. `tests/` mirrors the engine folders (`tests/core`, `tests/platform`, ...). Each test case is its own
CTest entry, labelled by suite. `smoke.HelloWindow` runs the sample for 120 frames and is labelled `smoke`, so
CI can skip it with `--label-exclude smoke` (`smoke.HelloRender` likewise). The `gpu` suite renders offscreen
on WARP and reads pixels back, so it runs in CI without a graphics card. Render graph tests use a recording
fake device (`tests/render/FakeDevice.h`). The reflection, scene and editor-core tests are
platform-independent; a `gpu` test renders a scene loaded from text. The editor UI tests run the panels in an
ImGui context without a window (clicks and drags all over the window, shortcuts), and `gpu` tests draw ImGui
and the Scene view on WARP. The `scripting` suite hosts the real .NET runtime: it loads
`tests/scripting/TestScripts` (two versions of one assembly, built into `bin/TestScripts/v1` and `v2`), runs
script components and hot-reloads between the versions. The `Assets` suite imports the files in
`tests/data/assets` (and a copy of the sample project) into temporary projects: GUIDs and `.meta` files, the
cache, re-imports after edits, renames and moves, settings changes; a `gpu` test draws imported assets and
checks that a re-import reloads them.
