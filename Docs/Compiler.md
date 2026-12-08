# C++ compiler

`mppc` compiles supported C++ source into editable `.gia` assets. It uses Clang to resolve entry functions and SDK calls, then lowers them through the same GraphBuilder, GraphIR validation, catalogue, and GIA exporter as the library. `mppc check` and `mppc compile` share the validated path.

The compiler only accepts the forms listed here. Other statements, signatures, and API calls produce diagnostics at their source locations.

## Client Boolean Filters

Select one `bool` function with `--entry`. Current return forms are a boolean literal, `IsCursorActive()`, and `!IsCursorActive()`. For example:

```cpp
#include <MiliastraPlusPlusAuthoring.h>

namespace Samples::Client
{
    bool KeepEntity()
    {
        return true;
    }
}
```

## Server Entity handlers

Bind a free `void()` function with `--event`. Event payloads are available in the event node but are currently left unused by the C++ source layer. `MonitorSignal` also needs a registered stage signal name, supplied with `--signal-name`.

Supported authoring calls include `PrintString`, `IncrementPersistentInteger(name, initialValue[, amount])`, `ReadPersistentInteger(name, initialValue)`, `WritePersistentInteger(name, value)`, `StartRepeatingTimer(name)`, and `SpawnRandomPrefabFromLists(prefabList, spawnPointGuidList)`. The increment amount defaults to `1`. Reading a persistent integer declares its graph variable with the supplied default; writing it changes that graph value. Automatic signed `int` locals can be initialized from an integer literal, another local, or a persistent read. A local can be updated with `value += amount` or `value = value + amount`, where the amount is a signed integer literal. These locals remain per-handler values and do not create graph variables. A supported `if/else` compares an initialized local or persistent read with a signed integer literal. Each arm may print once or return; one print may follow the branches when at least one arm continues. A final valueless `return;` is also supported. Starting a timer adds a FloatList graph variable named `<name>Sequence`; set it to an ascending list of trigger times in seconds in the graph editor. A counted loop accepts one print or `WritePersistentInteger(name, index)` in its body, plus an optional final `break` or `continue`. Other uses of the loop index are not supported yet.

The wave helper expects two graph variables with the names passed by the source: a `PrefabList` and a `GUIDList` of spawn-point entities. The compiler declares both as empty lists and also declares the empty integer list `WaveUnitTagIndexes`, which is passed to the prefab creation node. Populate these variables in the graph editor before test play. Each timer tick checks that both source lists are nonempty, selects one item from each, resolves the spawn-point entity's transform, and creates one prefab. The helper is terminal in a handler because the Server node graph's execution pins cannot preserve a continuation after this compound operation. It currently accepts only distinct literal variable names.

See the runnable files under `Samples/Client` and `Samples/Server` for the accepted syntax.

## Commands

The following commands assume the compiler has been built and staged as described in [the build guide](Build.md). Replace the example graph IDs with IDs that are suitable for the project receiving the asset.

`--graph-id` identifies the graph. For a Sandbox project asset, pass that project's level ID with `--level-id`; if omitted, it defaults to the graph ID. The timestamp in the asset path defaults to the current Unix time in seconds. Pass `--timestamp` when you need a repeatable path, such as in a test. `--file-name` sets the name stored in the asset path separately from the graph's display name. It defaults to the graph name with `.gia` appended. These options work with both client and server graphs.

```powershell
$Tool = ".\Bin\Debug-windows-x86_64\Miliastra++\mppc.exe"

& $Tool check Samples/Client/KeepEntity.cpp `
  --entry Samples::Client::KeepEntity `
  --target client-bool-filter --mode beyond `
  --graph-name "Keep Entity" --graph-id 93001 --unique-id 93002

& $Tool compile Samples/Client/CursorActiveFilter.cpp `
  --entry Samples::Client::KeepCursorActiveEntity `
  --target client-bool-filter --mode beyond `
  --graph-name "Cursor Active Filter" --graph-id 93003 --unique-id 93004 `
  --output .\CursorActiveFilter.gia

& $Tool compile Samples/Client/KeepEntity.cpp `
  --entry Samples::Client::KeepEntity `
  --target client-bool-filter --mode beyond `
  --graph-name "Keep Entity GraphIR" --graph-id 93005 --unique-id 93006 `
  --output .\KeepEntity.graph.json --emit graph-json

& $Tool compile Samples/Server/PersistentCounterBranch.cpp `
  --event EntityCreated=Samples::Server::OnCounterChecked `
  --target server-entity --mode beyond `
  --graph-name "Persistent Counter Branch" --graph-id 93007 --unique-id 93008 `
  --output .\PersistentCounterBranch.gia

& $Tool compile Samples/Server/CountedLoop.cpp `
  --event EntityCreated=Samples::Server::OnLoopRequested `
  --target server-entity --mode beyond `
  --graph-name "Counted Loop" --graph-id 93009 --unique-id 93010 `
  --output .\CountedLoop.gia

& $Tool compile Samples/Server/SignalReceiver.cpp `
  --event MonitorSignal=Samples::Server::OnWaveStartSignal --signal-name WaveStart `
  --target server-entity --mode beyond `
  --graph-name "Wave Start Signal" --graph-id 93011 --unique-id 93012 `
  --output .\WaveStartSignal.gia

& $Tool compile Samples/Server/RepeatingTimer.cpp `
  --event EntityCreated=Samples::Server::OnWaveStart `
  --target server-entity --mode beyond `
  --graph-name "Wave Timer Start" --graph-id 93013 --unique-id 93014 `
  --output .\WaveTimerStart.gia

& $Tool compile Samples/Server/RepeatingTimer.cpp `
  --event TimerTriggered=Samples::Server::OnWaveTick `
  --target server-entity --mode beyond `
  --graph-name "Wave Timer Tick" --graph-id 93015 --unique-id 93016 `
  --output .\WaveTimerTick.gia

& $Tool compile Samples/Server/ProjectChaosWave.cpp `
  --event MonitorSignal=Samples::Server::OnWaveStartSignal --signal-name ChaosWaveStart `
  --target server-entity --mode beyond `
  --graph-name "Project Chaos Wave Start" --graph-id 93017 --unique-id 93018 `
  --output .\ProjectChaosWaveStart.gia

& $Tool compile Samples/Server/ProjectChaosWave.cpp `
  --event TimerTriggered=Samples::Server::OnWaveTick `
  --target server-entity --mode beyond `
  --graph-name "Project Chaos Wave Tick" --graph-id 93019 --unique-id 93020 `
  --output .\ProjectChaosWaveTick.gia
```

GIA output requires `.gia`; canonical GraphIR output requires `.json`. Compilation does not replace an existing output unless `--replace` is supplied. The parent directory must exist unless `--create-parent` is supplied. Exit codes are `0` for success, `2` for command usage, `3` for source/profile errors, and `4` for output or artifact failures.
