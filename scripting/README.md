# scripting/

The C# side of AetherEngine.

- `AetherEngine.Scripting/` is the engine API that game scripts reference (`Script`, `GameObject`, `Transform`,
  `MeshRenderer`, `Log`, `Time`, `Color`, `AssetRef`, `Mathf`, and the `[Range]`, `[Tooltip]` and
  `[HideInInspector]` attributes), plus the managed half of the binding layer (`Interop/`). CMake builds it with
  `dotnet build` (target `AetherScriptingApi`) into `bin/managed`, next to its `runtimeconfig.json`.
- `Aether.Scripts.props` holds the settings every game script project imports.

The native half is `engine/scripting` (`Aether::Scripting`); see docs/architecture.md, "C# scripting".

## Writing a script

```csharp
using System.Numerics;
using AetherEngine;

namespace MyGame
{
    public class Rotator : Script
    {
        [Range(-360, 360), Tooltip("Degrees per second")]
        public float degreesPerSecond = 90f;   // public fields are saved in the scene and shown in the Inspector

        public override void OnCreate() { Log.Info($"Rotator on {GameObject.Name}"); }

        public override void OnUpdate(float dt)
        {
            Transform.Rotate(Vector3.UnitY, Mathf.DegToRad(degreesPerSecond) * dt);
        }

        public override void OnDestroy() { }
    }
}
```

- Every non-abstract class derived from `Script` with a public parameterless constructor is a component type,
  named by its full C# name (`MyGame.Rotator`) in scene files. Put scripts in a namespace so they never clash
  with a built-in component name.
- Field types the engine stores: `bool`, `int`, `uint`, `float`, `string`, `Vector2`, `Vector3`, `Vector4`,
  `Quaternion` (System.Numerics), `Color`, enums, `AssetRef`, `GameObject` (an object reference) and `List<T>` of
  any of these except `bool`. Other public fields are left out with a warning. `[NonSerialized]` and `readonly`
  fields are left out silently.
- Field initializers are the defaults of new components. The constructor runs once when the scripts load to
  read them, so do setup in `OnCreate`.
- The scene API (`GameObject`, `Transform`, `MeshRenderer`) is main-thread only and throws on other threads;
  `Log` works from any thread. Reading and writing a Transform goes straight to engine memory and allocates
  nothing.

## A script project

```xml
<Project Sdk="Microsoft.NET.Sdk">
  <Import Project="path/to/AetherEngine/scripting/Aether.Scripts.props" />
</Project>
```

`dotnet build` compiles it against `build/windows-dev/bin/managed/AetherEngine.Scripting.dll` and writes it to
`build/windows-dev/bin/Scripts`, where the editor and the samples load every `*.dll`. Pass
`-p:AetherBinDir=<full path of another build's bin folder>/` for another preset. A program that is running picks
up the rebuilt assembly within a second (hot reload) and keeps the components' field values.
