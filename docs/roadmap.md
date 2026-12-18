# Roadmap (spec)

1. **Repository skeleton, CMake, platform window and loop, logging, math, and tests.** Done.
2. DX12 RHI and render graph drawing a lit 3D mesh and a 2D sprite.
3. Scene, game objects, transforms, reflection, and saving and loading scenes as text.
4. Editor shell with Hierarchy, Inspector, Scene view gizmos and undo.
5. CoreCLR hosting, the C# API, script components and hot reload.
6. Asset importer with GUIDs and the cache.
7. Input, then physics in 2D and 3D, then audio.
8. Lighting and shadows, then the animator, then VFX.
9. UI and canvases, including world space.
10. Play mode, build and export with asset stripping, and a sample game that uses every system.

Out of scope for v1: other platforms, tilemaps, a profiler, navigation and AI, networking.

## Milestone 2 plan (next)

- `engine/rhi`: device, queues, command lists, descriptor heaps (shader-visible, bindless-style), resource
  and pipeline creation, swap chain on the `HWND` from `IWindow::GetNativeHandle()`, fence-based frame
  pacing with N frames in flight, D3D12 debug layer and GPU-based validation in Debug.
- Shaders: HLSL compiled with DXC (vcpkg `directx-dxc`), shader model 6.6.
- `engine/render`: render graph with transient resources and automatic barriers.
- One pipeline for 2D and 3D (spec): a lit mesh pass and a sprite pass in the same graph.
- Window resize through `WindowPixelSizeChanged`, vsync present replaces the `maxFps` cap.
