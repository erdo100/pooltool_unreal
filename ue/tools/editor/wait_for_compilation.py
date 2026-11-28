"""Wait in a running editor until shaders and assets have compiled, then quit it.

Used by ``ue\\tools\\prefill_ddc.ps1`` (editor mode, offscreen rendering): the editor opens
the default level, compiles what it needs into the shared derived data cache
(%LOCALAPPDATA%\\pooltool_unreal\\DDC), and this script quits once nothing is left to
compile for a while, or after ``--max-minutes``. It logs ``PTPREFILL`` lines that the
PowerShell side reads: progress every 10 s and one ``PTPREFILL done`` or ``PTPREFILL
stopped`` line at the end.

Arguments: ``[--max-minutes N]`` (default 45), ``[--quiet-seconds S]`` (default 20).
"""

from __future__ import annotations

import sys
import time

import unreal

args = sys.argv[1:]
MAX_SECONDS = (
    60.0 * float(args[args.index("--max-minutes") + 1])
    if "--max-minutes" in args
    else 45 * 60.0
)
QUIET_SECONDS = (
    float(args[args.index("--quiet-seconds") + 1])
    if "--quiet-seconds" in args
    else 20.0
)

library = unreal.PtEditorLibrary
state = {
    "start": time.time(),
    "last_report": 0.0,
    "quiet_since": None,
    "frames": 0,
    "peak": 0,
    "handle": None,
}


def finish(word: str) -> None:
    elapsed = time.time() - state["start"]
    shaders = library.get_num_remaining_shader_jobs()
    assets = library.get_num_remaining_asset_compilations()
    unreal.log(
        f"PTPREFILL {word} after {elapsed:.0f} s, {state['frames']} frames, "
        f"peak {state['peak']} shader jobs queued, {shaders} shader jobs and {assets} assets left"
    )
    unreal.unregister_slate_post_tick_callback(state["handle"])
    # -ExecutePythonScript ends the editor once the script is no longer kept alive.
    unreal.EditorPythonScripting.set_keep_python_script_alive(False)


def tick(delta_seconds: float) -> None:
    state["frames"] += 1
    now = time.time()
    shaders = library.get_num_remaining_shader_jobs()
    assets = library.get_num_remaining_asset_compilations()
    state["peak"] = max(state["peak"], shaders)
    if now - state["last_report"] >= 10.0:
        state["last_report"] = now
        unreal.log(
            f"PTPREFILL progress {now - state['start']:.0f} s: {shaders} shader jobs, {assets} assets compiling"
        )
    busy = shaders > 0 or assets > 0 or state["frames"] < 60
    if busy:
        state["quiet_since"] = None
    elif state["quiet_since"] is None:
        state["quiet_since"] = now
    if state["quiet_since"] is not None and now - state["quiet_since"] >= QUIET_SECONDS:
        finish("done")
    elif now - state["start"] >= MAX_SECONDS:
        finish("stopped")


# Without this, -ExecutePythonScript ends the editor as soon as this file has run.
unreal.EditorPythonScripting.set_keep_python_script_alive(True)
state["handle"] = unreal.register_slate_post_tick_callback(tick)
unreal.log(
    f"PTPREFILL started (limit {MAX_SECONDS / 60:.0f} min, quiet {QUIET_SECONDS:.0f} s)"
)
