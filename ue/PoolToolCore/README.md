# PoolToolCore

Engine-independent C++20 for the Unreal front end: standard library only, no Unreal
headers, nothing thrown, no RTTI. The same sources build in the test executable here
and inside the Unreal module `PoolToolUE` (`ue/PoolToolUE/Source/PoolToolUE`, compiled
from here by `Private/Core/PoolToolCoreUnity.cpp`). It implements
`ue_port/CONTRACT.md`:

| Header | What | Contract |
|---|---|---|
| `TrajectoryFrame.h` | `ParseTrajectoryFrame` (bytes to per-ball sample arrays, validated), `EncodeTrajectoryFrame` (for tests and the mock link) | 4.1, 4.2 |
| `Units.h` | pooltool (m, right-handed) to Unreal (cm, left-handed, Z up) and back: positions, directions, quaternions, phi and yaw, `WorldRotation` | 4.4 |
| `Sampling.h` | a ball's pose at any time t: position lerp, rotation slerp (short arc), clamping, hiding pocketed and off-table balls | 4.3 |
| `ImageFrame.h` | image frame codec and `PackBgra8` (Unreal's FColor read-back to RGB, or to gray exactly as pooltool's `rgb2gray`) | 5 |
| `VectorMath.h` | `PtVector`/`PtQuat` (pooltool) and `UeVector`/`UeQuat` (Unreal) as separate types; quaternion product, rotate, slerp | |
| `Result.h` | value or error message, since Unreal builds without exceptions | |

## Build and test

```
ue\PoolToolCore\build_tests.cmd              (from anywhere; Windows, MSVC 14.50)
ue\PoolToolCore\build_tests.cmd --no-fixtures
```

It compiles `src\` once as Unreal would (exceptions and RTTI off, file by file and as
the unity file `src\PoolToolCoreUnity.inl`), builds `build\PoolToolCoreTests.exe`,
writes fixtures with the venv's Python (`tests\make_fixtures.py`: frames encoded by
ptserver itself, and the poses expected from them computed independently in Python),
and runs the tests against them and, once A3's golden shots exist, against
`ue\fixtures\*.pttr`. Everything goes to `build\`, which git ignores. `PTCORE_VCVARS`
and `PTCORE_PYTHON` override the paths of `vcvars64.bat` and of the venv's
`python.exe` (default `<repo>\.venv\Scripts\python.exe`).

## Behaviour worth knowing

- **Validation** (`ParseTrajectoryFrame`): magic, version 1, finite positive `dt`,
  complete ball table; ids non-empty, valid UTF-8, zero-padded, unique (32 bytes
  without a terminator is fine); no unknown flag bits; at least one sample per ball;
  exactly as many bytes as the counts say; every value finite; `t` non-decreasing; every
  rotation a unit quaternion (|q| within 1e-3 of 1); the first rotation the identity
  (within 1e-4). The reserved header field is ignored, as ptserver's `decode_shot` does.
  This is stricter than `decode_shot`, which checks only the structure.
- **Sampling**: before the first sample the first holds, after the last the last;
  `POCKETED` or `LEFT_TABLE` hide the ball after its last sample (at exactly that time
  it is shown). With two equal neighbouring times the later sample applies from that
  time on. A NaN time counts as before the start.
- **Rotations** are relative to the ball's rotation at the start of the shot; the
  actor's rotation is `WorldRotation(Relative, Start)` = `Relative * Start` in FQuat's
  product.
- **phi and yaw**: `UnrealYawFromPhi` wraps into (-180, 180], `PhiFromUnrealYaw` into
  [0, 360).
- A new source file goes into `src\PoolToolCoreUnity.inl` as well.
