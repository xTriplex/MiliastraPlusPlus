# Importing graphs into Sandbox

Import a `.gia` file through Sandbox's asset import flow. Choose the asset type that matches the graph:

- Client filters: **Boolean Filter Node Graph**
- Server entity graphs: **Server Node Graph**

An imported filter appears as an external asset; it does not open in a graph editor. To use one, open a component that supports local filters, set **Local Filter** to **Boolean Filter**, then choose the graph under **Filter Node Graph**. A Tab component has both settings.

Server graphs can be opened from the Server Node Graph Resource Explorer. For a graph that uses `Monitor Signal`, compile it with `--signal-name` to set the signal name in the graph. Add a signal with the same name to the stage's Signal Manager too. A timer named `ChaosWave` reads its trigger times from the `ChaosWaveSequence` FloatList variable, in ascending seconds.

## Project Chaos wave sample

The sample makes two Server graphs: a start graph and a timer tick graph. Import both as Server Node Graph assets. Add `ChaosWaveStart` to the stage's Signal Manager, then bind a `Send Signal` action with that name to an interaction, such as a Tab dialogue option.

Before test play, set these graph variables:

- `ChaosWaveSequence`: timer trigger times in ascending seconds.
- `EnemyPrefabs`: one or more prefab IDs that exist in the stage.
- `SpawnPointGuids`: GUIDs of stage entities with usable transforms.
- `WaveUnitTagIndexes`: leave empty for this sample.

Each tick picks a prefab and a spawn point, then creates the prefab at that entity's location and rotation. An empty prefab or spawn-point list should skip spawning.

## Sample checks

The Entity Created Server graph has been imported and inspected in Sandbox. The latest Client filter export still needs an import check: confirm it appears under Boolean Filters, then assign it to a Tab and test it. The Sandbox-made cursor filter used to verify the format has an empty enum payload on its client pins, omits `alreadySetVal` on the return value, and includes `filePath` and `gameVersion` in the root. For project-backed graphs, pass the level ID with `--level-id`; by default, it matches the graph ID. Use `--file-name` if the asset filename should differ from the graph's display name.

The wave graphs have been checked against Sandbox's `Monitor Signal` example. Import them into a stage and test signal receipt, two timer ticks, an empty prefab or spawn-point list, and starting the wave twice. Confirm that spawned prefabs use the configured IDs and appear at the selected spawn points.

The counter and loop samples pass decoded graph checks. Test repeated event firings and loop exits in Sandbox before relying on their runtime behavior.
