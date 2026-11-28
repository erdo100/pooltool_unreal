"""Run ``viewer_check.py`` and ``export_check.py`` with a packaged game (wave E5).

From the checkout root, with the venv's Python::

    set PYTHONNOUSERSITE=1
    .venv\\Scripts\\python.exe ue\\packaging\\run_tool_checks.py --exe <folder>\\PoolToolUE.exe
    .venv\\Scripts\\python.exe ue\\packaging\\run_tool_checks.py --exe <exe> --only viewer --res 1920x1080

Both checks start the uncooked project through ``UnrealEditor-Cmd.exe <project> -game``
(``ue\\tools\\pt_unreal.py``). This wrapper points ``pt_unreal`` at the packaged exe and
drops the project, so ``pt.show(backend="unreal")`` and the frame export start the
packaged game instead (``ptserver.launch``: the executable, no project), then runs the
checks' own ``main`` unchanged. Exit code: 0 when
every selected check passed.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "ue" / "tools"))

import pt_unreal  # noqa: E402


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", type=Path, required=True, help="the packaged PoolToolUE.exe")
    parser.add_argument("--only", choices=("viewer", "export"))
    parser.add_argument("--res", default="1280x720", help="the viewer check's WIDTHxHEIGHT")
    args = parser.parse_args(argv)
    if not args.exe.is_file():
        print(f"no such executable: {args.exe}")
        return 1
    exe = args.exe.resolve()
    pt_unreal.editor_cmd_exe = lambda: exe  # type: ignore[assignment]
    pt_unreal.PROJECT = None  # type: ignore[assignment]  # a packaged game takes no project

    import export_check  # noqa: E402
    import viewer_check  # noqa: E402

    code = 0
    if args.only in (None, "viewer"):
        code |= viewer_check.main(["--tag", "viewer_check_packaged", "--res", args.res])
    if args.only in (None, "export"):
        code |= export_check.main(["--tag", "export_check_packaged"])
    return code


if __name__ == "__main__":
    sys.exit(main())
