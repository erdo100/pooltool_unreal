"""Check frame export from Python end to end: every format, read back (wave D).

From the checkout root, with the venv's Python::

    set PYTHONNOUSERSITE=1
    .venv\\Scripts\\python.exe ue\\tools\\export_check.py
    .venv\\Scripts\\python.exe ue\\tools\\export_check.py --formats npy zip --size 320x200

(Backslashes doubled above only because this is a Python docstring.)

It simulates a short pool shot with pooltool and calls ``ptserver.frames.export_frames``
once per format (zip, dir, hdf5, npy, gzip, gif): each call serves ``render_frames`` in
this process and starts this project as a game in export mode (offscreen,
``launch.EXPORT_ARGS``). Every file is read back with pooltool's own readers (the gif
with Pillow) and checked: the frame count is ``frames.expected_frame_count``, the size
and channels are as asked, the lossless formats equal the ``npy`` stack and the gif is
close to it, and the frames change over the shot. One frame of the ``npy`` stack is
written as a PNG to look at.

Output: ``ue/PoolToolUE/Saved/Screenshots/<--tag>/`` (ignored by git). The script holds
the tools' locks (``ue-build``, ``gpu``). Exit code 0 when every check passes.
"""

from __future__ import annotations

import argparse
import shutil
import sys
import time
from pathlib import Path

import numpy as np
import pt_unreal
from PIL import Image, ImageSequence

import pooltool as pt
from pooltool.ani.image.io import GzipArrayImages, HDF5Images, ImageZip, NpyImages
from ptserver import frames
from ptserver.trajectory import DEFAULT_DT, decode_shot, encode_shot


def short_shot() -> pt.System:
    """A nine-ball rack hit softly: a few balls move for a few seconds"""
    table = pt.Table.from_game_type(pt.GameType.NINEBALL)
    balls = pt.get_rack(pt.GameType.NINEBALL, table)
    system = pt.System(table=table, balls=balls, cue=pt.Cue(cue_ball_id="cue"))
    system.cue.set_state(V0=2.5, phi=pt.aim.at_ball(system, "1"))
    pt.simulate(system, inplace=True)
    return system


def gif_frames(path: Path) -> tuple[np.ndarray, list[int]]:
    """The gif's frames and their durations (ms); Pillow merges equal neighbours"""
    with Image.open(path) as gif:
        images, durations = [], []
        for frame in ImageSequence.Iterator(gif):
            images.append(np.array(frame.convert("RGB")))
            durations.append(int(frame.info.get("duration", 0)))
    return np.array(images), durations


def read_back(fmt: str, path: Path, shape: tuple[int, ...]) -> np.ndarray:
    if fmt in ("zip", "dir"):
        return ImageZip.read(path)
    if fmt == "hdf5":
        return HDF5Images.read(path)
    if fmt == "npy":
        return NpyImages.read(path)
    if fmt == "gzip":
        return GzipArrayImages.read(path).reshape(shape)  # gzip stores no shape
    return gif_frames(path)[0]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--formats", nargs="+", default=list(frames.FORMATS))
    parser.add_argument("--size", default="480x300", help="WIDTHxHEIGHT")
    parser.add_argument("--fps", type=float, default=30.0)
    parser.add_argument("--tag", default="export_check")
    parser.add_argument(
        "--exe", type=Path, help="a packaged PoolToolUE.exe instead of the project"
    )
    args = parser.parse_args(argv)
    if args.exe is not None:
        pt_unreal.use_packaged_game(args.exe)
    width, height = (int(v) for v in args.size.lower().split("x"))
    out_dir = pt_unreal.SCREENSHOT_DIR / args.tag
    shutil.rmtree(out_dir, ignore_errors=True)
    out_dir.mkdir(parents=True)

    system = short_shot()
    t_end = max(
        float(track.samples[-1, 0])
        for track in decode_shot(encode_shot(system, DEFAULT_DT)).balls.values()
    )
    count = frames.expected_frame_count(t_end, args.fps)
    shape = (count, height, width, 3)
    print(f"shot: {len(system.events)} events, t_end {t_end:.3f} s -> {count} frames")

    # npy first: the reference the other formats are compared with.
    order = sorted(args.formats, key=lambda fmt: fmt != "npy")
    names = {"zip": "frames.zip", "gif": "frames.gif", "dir": "frames_dir"}
    stacks: dict[str, np.ndarray] = {}
    failures: list[str] = []
    with pt_unreal.tool_locks("export_check.py"):
        for fmt in order:
            log = pt_unreal.LOG_DIR / f"export_check-{fmt}.log"
            target = out_dir / names.get(fmt, f"frames.{fmt}")
            start = time.perf_counter()
            written = frames.export_frames(
                system,
                target,
                fmt,
                size=(width, height),
                fps=args.fps,
                executable=pt_unreal.game_executable(),
                project=pt_unreal.game_project(),
                extra_args=["-NoLiveCoding", f"-abslog={log}"],
            )
            seconds = time.perf_counter() - start
            stack = read_back(fmt, Path(written), shape)
            stacks[fmt] = stack
            size = sum(
                f.stat().st_size for f in Path(written).rglob("*") if f.is_file()
            )
            size = size or Path(written).stat().st_size
            line = f"{fmt}: {written}, {size / 1024:.0f} KiB, {seconds:.1f} s, read back {stack.shape}"
            problems = pt_unreal.log_problems(log)
            if fmt == "gif":
                # Pillow may merge equal neighbouring frames into one longer frame, and
                # a gif stores durations in centiseconds (33.3 ms becomes 30): check the
                # playing time to 10 ms per frame, and the first frame.
                _, durations = gif_frames(Path(written))
                wanted = count * 1000.0 / args.fps
                line += f", {len(durations)} gif frames, {sum(durations)} ms (expected {wanted:.0f})"
                if abs(sum(durations) - wanted) > 10.0 * len(durations):
                    failures.append(
                        f"gif: plays {sum(durations)} ms, expected {wanted:.0f}"
                    )
                if "npy" in stacks:
                    first = np.abs(
                        stack[0].astype(np.int16) - stacks["npy"][0].astype(np.int16)
                    )
                    line += f", first frame mean |diff| to npy {first.mean():.2f}"
                    if first.mean() > 12.0:  # a 256-colour palette
                        failures.append(
                            f"gif: first frame differs by {first.mean():.2f}"
                        )
            elif stack.shape != shape:
                failures.append(f"{fmt}: shape {stack.shape}, expected {shape}")
            elif fmt != "npy" and "npy" in stacks:
                diff = np.abs(stack.astype(np.int16) - stacks["npy"].astype(np.int16))
                line += f", mean |diff| to npy {diff.mean():.3f} (max {diff.max()})"
                if diff.max() > 0:  # lossless, and each run renders the same frames
                    failures.append(
                        f"{fmt}: differs from npy by {diff.mean():.3f} on average"
                    )
            failures += [f"{fmt}: {p}" for p in problems]
            print(line)

    reference = stacks.get("npy")
    if reference is not None:
        moved = np.abs(reference[-1].astype(np.int16) - reference[0].astype(np.int16))
        changed = int((moved.max(axis=-1) > 40).sum())
        print(
            f"first to last frame: {changed} pixels changed by more than 40 levels, "
            f"frame 0 mean {reference[0].mean():.1f}"
        )
        if changed < 20:
            failures.append("the frames do not change over the shot")
        for index in (0, count // 3, count - 1):
            png = out_dir / f"frame_{index:03d}.png"
            Image.fromarray(reference[index]).save(png)
            print(f"  {png}")
    for failure in failures:
        print(f"FAILED {failure}")
    print("export_check: ok" if not failures else "export_check: FAILED")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
