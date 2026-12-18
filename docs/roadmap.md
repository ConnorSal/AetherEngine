# Roadmap (spec)

1. **Repository skeleton, CMake, platform window and loop, logging, math, and tests.** Done.
2. **DX12 RHI and render graph drawing a lit 3D mesh and a 2D sprite.** Done.
3. **Scene, game objects, transforms, reflection, and saving and loading scenes as text.** Done.
4. **Editor shell with Hierarchy, Inspector, Scene view gizmos and undo.** Done.
5. **CoreCLR hosting, the C# API, script components and hot reload.** Done.
6. Asset importer with GUIDs and the cache.
7. Input, then physics in 2D and 3D, then audio.
8. Lighting and shadows, then the animator, then VFX.
9. UI and canvases, including world space.
10. Play mode, build and export with asset stripping, and a sample game that uses every system.

Out of scope for v1: other platforms, tilemaps, a profiler, navigation and AI, networking.

## Milestone 2 (done)

- `engine/rhi` (`Aether::Rhi`): device, direct queue, frame command lists, descriptor heaps (one
  shader-visible bindless heap), buffers, textures, pipelines, swap chain on the `HWND` from
  `IWindow::GetNativeHandle()`, fence-based pacing with 2 frames in flight, deferred destruction, D3D12 debug
  layer (messages go to the log) and GPU-based validation in Debug. D3D12 Agility SDK runtime shipped next to
  each executable.
- Shaders: HLSL compiled at build time with DXC (vcpkg `directx-dxc`), shader model 6.6.
- `engine/render` (`Aether::Render`): render graph with pass culling, transient textures (pooled across frames
  and shared between passes when lifetimes don't overlap) and automatic barriers; the `Renderer`.
- One pipeline for 2D and 3D (spec): Scene (lit PBR meshes) -> Sprites -> Tonemap, all in one graph.
- Window resize through `WindowPixelSizeChanged`; vsync present replaces the `maxFps` cap.
- Sample `HelloRender`; GPU tests on the WARP software rasterizer run in CI.

## Milestone 3 (done)

- `engine/reflection` (`Aether::Reflection`): data-only type metadata (`TypeInfo`, `FieldInfo`, `EnumInfo`)
  with type IDs hashed from names, so C# types (milestone 5) register the same way at run time; a
  format-neutral `DataNode` tree; the YAML-style text reader and writer; one reflection-driven serializer
  with per-type versions and upgrade steps.
- `engine/scene` (`Aether::Scene`): `Scene`, game objects as generation-checked `Entity` handles with random
  64-bit stable IDs, an ordered transform hierarchy, components in packed sparse-set arrays, built-in
  Transform, Camera, MeshRenderer, SpriteRenderer and Light, and scene files (`docs/scene-format.md`).
- `engine/scenerender` (`Aether::SceneRender`): `SceneRenderer` draws a scene's components with the renderer.
- Sample `HelloScene`: builds a scene, saves it, loads it back, renders it and reloads the file when it changes.

## Milestone 4 (done)

- Dear ImGui (docking branch, from vcpkg) in the editor with our own backends: a renderer backend on the RHI
  (`editor/shaders/ImGui.hlsl`, drawn in the renderer's overlay pass) and a platform backend fed by the engine's
  keyboard, mouse and text events.
- Docked panels: Hierarchy (tree, multi-select, drag to re-parent and reorder, rename, search), Inspector
  (fields drawn from reflection: numbers, vectors, colours, enums, asset references, object references, lists
  and nested structs; add, remove and reset components; edits of several selected objects with mixed values),
  Scene view (the scene rendered into its own target, fly and orbit camera, click picking, grid, icons, and
  move, rotate and scale gizmos in world or local space with snapping), Console (the log ring buffer, filters).
- Undo and redo as commands over scene changes (`editor/core`, no ImGui, tested on every platform); a
  continuous drag or edit is one step.
- New, open, save and save as from the editor with native file dialogs and an unsaved-changes prompt.

## Milestone 5 (done)

- `engine/scripting` (`Aether::Scripting`): .NET 10 CoreCLR hosted through nethost and hostfxr; the binding
  layer (two function pointer tables); `ScriptEngine` with script instances and hot reload.
- `scripting/AetherEngine.Scripting`: the C# engine API (`Script` with `OnCreate`, `OnUpdate(float dt)` and
  `OnDestroy`; `GameObject`, `Transform`, `MeshRenderer`, `Log`, `Time`, `Color`, `AssetRef`, attributes) and one
  collectible `AssemblyLoadContext` per script assembly.
- Script components: public fields registered as reflection metadata at run time (`refl::MakeDynamicType`,
  `DynamicComponentPool`), so they are saved in scene files and edited in the Inspector with undo.
- Hot reload after `dotnet build`, keeping field values; scripts that disappear keep their data.
- Sample `HelloScripts` with C# scripts; the editor's Scripts menu; `scripting` tests on the real runtime.

## Milestone 6 (done)

- `engine/jobs` (`Aether::Jobs`): a worker pool with dependencies between jobs, `Wait` that helps run other jobs,
  and `ParallelFor`. Imports and block compression run on it.
- `engine/assets` (`Aether::Assets`): stable 128-bit asset GUIDs in `.meta` files next to each asset; importers
  for glTF 2.0 (cgltf), FBX (ufbx), PNG/JPG/TGA/HDR textures (stb_image) compressed to BC1/3/4/5/6H/7 with
  mip maps (DirectXTex), WAV/OGG/MP3 audio (probed with miniaudio, kept encoded) and TTF/OTF fonts turned into
  signed distance field atlases (stb_truetype); a content-addressed import cache in `Library/ImportCache`
  (keyed by a hash of the source, settings, importer version and dependencies); the `AssetDatabase` with a file
  watcher that re-imports changed files, and that keeps GUIDs through renames and moves.
- `AssetRef` is now a GUID in C++, in C# and in scene files. Scenes from earlier milestones still load
  (`builtin/Cube` and the like).
- The RHI creates block-compressed textures with full mip chains; the `SceneRenderer` loads meshes, textures
  and materials by GUID and reloads them when they are re-imported (hot reload without restarting).
- Editor: projects (`--project`, File > Open Project), the Assets panel (folders, thumbnails, search, rename,
  move, reimport), import settings in the Inspector, asset fields with pickers and drag and drop, and models
  dragged into the Scene view or the Hierarchy become game objects.
- `samples/SampleProject`: models, textures, a sky, audio, a font and a demo scene; the editor opens it by
  default.

## Milestone 7 plan (next)

- Input, then physics in 2D and 3D (Box2D v3, Jolt), then audio (miniaudio) playing the imported clips.
