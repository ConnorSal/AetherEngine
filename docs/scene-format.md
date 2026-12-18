# Scene file format

Scenes are saved as plain text (`.scene`) so they can be read, edited by hand, diffed and merged in Git
**(spec)**. The text is a strict subset of YAML 1.2 that the engine writes and reads itself
(`aether/reflection/Yaml.h`); every file the engine writes is valid YAML.

## Example

```yaml
# AetherEngine scene. Plain text with stable IDs so it merges in Git.
# See docs/scene-format.md before editing by hand.
format: AetherScene
version: 1
name: Hello Scene
settings:
  ambientLight: [0.08, 0.09, 0.11]
objects:
  - id: 35b90afc872a7eb6
    name: Cube
    parent: 3a6ac0b42254e28e
    order: 0
    components:
      Transform:
        position: [0, 0, 0]
        rotation: [0, 0, 0, 1]
        scale: [1, 1, 1]
      MeshRenderer:
        mesh: 00000000000000000000000000000101
        baseColor: [0.9, 0.35, 0.1, 1]
        metallic: 0
        roughness: 0.5
        baseColorTexture: null
  - id: 3a6ac0b42254e28e
    name: Spinner
    order: 0
    components:
      Transform:
        position: [-0.9, 0.6, 0]
        rotation: [0, 0, 0, 1]
        scale: [1, 1, 1]
```

## Layout

| Key        | Meaning                                                                                  |
|------------|------------------------------------------------------------------------------------------|
| `format`   | Always `AetherScene`. Anything else is refused.                                          |
| `version`  | Version of the file layout (`kSceneFormatVersion`, now 1). Newer files are refused.      |
| `name`     | The scene's name.                                                                        |
| `settings` | Scene-wide values (`SceneSettings`).                                                     |
| `objects`  | Every game object, as a flat list sorted by `id`.                                        |

Each object has:

- `id`: its **stable ID**, 16 hex digits (64 random bits). Given once, when the object is created, and never
  changed. References to other objects (`Entity` fields) are saved as these IDs.
- `name`.
- `parent`: the parent's ID. Left out for root objects.
- `order`: its position among its siblings (or among the root objects), from 0.
- `components`: one entry per component, keyed by type name. `Transform` comes first, the rest follow in
  name order. Each component lists every saved field in the order its type declares them.

Values: numbers in their shortest exact form (`0.1`, `1`, `1e-07`), vectors and quaternions as
`[x, y, z]` / `[x, y, z, w]`, enums by name (`Perspective`), asset references as their GUID
(32 hex digits from the asset's `.meta` file; the built-in Cube, Sphere and Plane meshes are
`...0101`, `...0102` and `...0103`; `null` for none). Files from before milestone 6 named assets with text IDs
such as `builtin/Cube`; those still load, text plain or in double quotes when needed.

## Why it merges well

- **Flat list sorted by random IDs.** Two people adding objects in two branches insert blocks at
  different places, so Git merges them without a conflict. A file is never reordered by a save.
- **Hierarchy stored in the child.** Re-parenting an object changes one line in that object, not a children
  list in two parents.
- **Deterministic output.** Saving an unchanged scene gives the same bytes, so a diff shows only real edits.
- **One value per line.** Changing a colour touches one line.

When a merge does conflict, the loader recognises leftover `<<<<<<<` / `=======` / `>>>>>>>` lines and names
the line, instead of reporting a confusing syntax error.

## Reading rules

Loading is forgiving, so scenes survive code changes. These become warnings (with line numbers), not
failures:

- a missing field keeps its default value; an unknown field is skipped;
- a value of the wrong type keeps the default;
- an unknown component type (for example a C# script whose assembly isn't loaded) is **kept as it is** and
  written back on the next save;
- a missing or circular `parent` makes the object a root; a duplicate or missing `id` skips the object;
- a reference to an ID no object has becomes null.

Only files that aren't scenes at all (bad YAML, wrong `format`, newer `version`) fail to load, and then the
scene in memory is left unchanged.

## Versioning

- The file layout has `version` at the top. A future layout change bumps it, and the loader converts older
  files.
- Each component type has its own version (`TypeInfo::version`). Types above version 1 write
  `_version: N` as their first field, and their `upgrade` function converts data written by an older
  version before it is read (for example, a renamed field).

## Supported YAML

Block maps and lists indented with spaces, flow lists (`[1, 2, 3]`), the empty map `{}`, plain,
`"double-quoted"` and `'single-quoted'` text, `~` / `null` and `#` comments. Not supported (an error with the
line number): tabs for indentation, anchors and aliases, tags, multi-line text (`|`, `>`), flow maps with
content and several documents in one file.

Note for other tools: IDs are written without quotes. A general-purpose YAML library may read an all-digit
ID such as `0000000000000010` as a number; treat `id`, `parent` and `Entity` fields as strings.
