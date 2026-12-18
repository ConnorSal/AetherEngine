# Roadmap (spec)

1. **Repository skeleton, CMake, platform window and loop, logging, math, and tests.** Done.
2. **DX12 RHI and render graph drawing a lit 3D mesh and a 2D sprite.** Done.
3. Scene, game objects, transforms, reflection, and saving and loading scenes as text.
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

## Milestone 3 plan (next)

- `engine/scene`: scenes and game objects, transform hierarchy, components in packed arrays.
- `engine/reflection`: type metadata for C++ components (C# types join in milestone 5).
- Text scene format with stable IDs, saved and loaded, merge-friendly (spec).
- The renderer takes Mesh Renderer, Sprite Renderer, Camera and Light components instead of direct calls.
