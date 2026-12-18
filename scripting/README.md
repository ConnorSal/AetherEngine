# scripting/

C# side of AetherEngine. `AetherEngine.Scripting` is the engine API that game scripts reference.

Milestone 1 holds only the `Script` base class so the target exists. Milestone 5 adds:

- CoreCLR hosting through `nethost`/`hostfxr` (in `engine/`), targeting .NET 10.
- The binding layer: unmanaged function pointers in both directions.
- Hot reload with one collectible `AssemblyLoadContext` per script assembly.

Build it with `-DAETHER_BUILD_SCRIPTING=ON` (needs the .NET 10 SDK), or directly with
`dotnet build scripting/AetherEngine.Scripting`.
