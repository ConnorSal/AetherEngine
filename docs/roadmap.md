# Roadmap (spec)

1. **Repository skeleton, CMake, platform window and loop, logging, math, and tests.** Done.
2. **DX12 RHI and render graph drawing a lit 3D mesh and a 2D sprite.** Done.
3. **Scene, game objects, transforms, reflection, and saving and loading scenes as text.** Done.
4. Editor shell with Hierarchy, Inspector, Scene view gizmos and undo.
5. CoreCLR hosting, the C# API, script components and hot reload.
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

## Milestone 4 plan (next)

- Dear ImGui in the editor, docked panels: Hierarchy, Inspector (drawn from reflection), Scene view with
  gizmos, Console (the log ring buffer).
- Undo and redo as commands over scene changes; edits of several selected objects.
- Open and save scenes from the editor.
