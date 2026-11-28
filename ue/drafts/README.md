# Unreal drafts (module PoolToolUE)

**Status: drafts. Not compiled against Unreal and not tested in Unreal** (wave A ran
before Unreal was installed). What was checked: they compile at `/W4 /WX` without
exceptions and RTTI, also as DLL export and import, against the hand-written stand-in
headers in `syntax_check/FakeUnreal/`, and their smoke tests pass there
(`syntax_check\check_drafts.cmd`). The stand-ins imitate only the slice of Unreal's
API the drafts use, written from memory of UE 5.x; they prove the drafts are
consistent C++ and agree with ptserver's messages, nothing about Unreal itself.

| File | What | For |
|---|---|---|
| `PoolToolUE/Public/PtUnits.h` | CONTRACT.md 4.4 with `FVector`/`FQuat`: locations, directions, rotations, table points (`FPtVec2`), yaw and phi, `WorldRotation` | C2, C4, C8, C11 |
| `PoolToolUE/Public/PtTrajectory.h` | `FPtTrajectory::Parse` of a shot's binary frame, `Sample`/`SampleAll` at any time (`FPtBallPose`: location in cm, rotation, visible) | C1, C2, C13, C14 |
| `PoolToolUE/Public/PtImageFrame.h` | `PtImageFrame::Encode`: `FColor` pixels to one image frame, RGB or pooltool's gray | C14 |
| `PoolToolUE/Public/PtProtocol.h` | protocol v1: constants, envelope, a struct per common type and per message with `ToJson`/`FromJson` on `FJsonObject`; `Parse`, `Serialize`, `Build`, `BuildRequest`, `BuildAnswer`, `ReadBody` | C1 and every package that talks to the server |
| `PoolToolUE/Private/PtJson.*` | strict field reading (types checked on `FJsonValue::Type`, since `TryGet*Field` converts between types) and value builders | |
| `PoolToolUE/Private/PoolToolCoreUnity.cpp` | compiles `ue/PoolToolCore/src` into the module | |
| `PoolToolUE/PoolToolUE.Build.cs` | the include paths PoolToolCore needs (B1 owns the real one) | B1 |
| `syntax_check/` | stand-in headers, `DraftSmokeTests.cpp`, `check_drafts.cmd`; delete once the drafts live in the Unreal project | |

Protocol structs keep pooltool's units and axes, as on the wire; convert with
`PtUnits` where a value meets the scene, never in the structs.

**Not in the structs yet** (optional fields the contract gained at the wave A merge;
the drafts ignore them like any unknown field, and the smoke test lists them as
`not yet in the drafts`, see `NotYetInTheDrafts`): `session` in `hello`, `welcome`
and `state` and `resumed` in `welcome` and `state` (C1, resume after a crash);
`table_geometries` and `game_defaults` in `welcome` (C7, the game setup menu);
`cushion_width`, `cushion_height`, `diamonds` and `carom` in `TableGeometry` (C3, the
procedural carom table); `up` in `Camera` (C5). Whoever adds one removes it from
`NotYetInTheDrafts`.

## Moving them into the Unreal project (wave B/C)

1. Copy `PoolToolUE/Public` and `PoolToolUE/Private` into the module; set
   `PoolToolCoreFromModule` in the Build.cs to where `ue/PoolToolCore` is from the
   module folder.
2. Build, then turn the smoke tests into automation tests. Check in Unreal what the
   stand-ins cannot show:
   - **integers on the wire**: `{"type":"replay","id":7,"shot_index":3}` must come out
     without `.0` (ptserver refuses a fractional `id`). If `TJsonWriter` writes
     `7.0`, change `PtJson::Integer` to `FJsonValueNumberString`.
   - `FJsonObject` field-name parameters (`FStringView` in 5.5+, `const FString&`
     before) and `FJsonSerializer::Deserialize` into a `TSharedPtr<FJsonValue>`.
   - that C4251 is off in Unreal's compiler setup (the stand-in DLL check turns it off).
   - PoolToolCore under Unreal's flags (unity build, the module's floating-point mode).
   - `FColor` byte order B, G, R, A (`PtImageFrame`).
3. Rerun the golden fixtures of A3 (`ue/fixtures`) through `FPtTrajectory` and compare
   with their `.expected.json`.
