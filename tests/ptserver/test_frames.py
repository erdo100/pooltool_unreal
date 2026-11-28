"""Frame export (package A8): ``ptserver.frames`` against a fake Unreal.

The fake (``fake_unreal_export.py``) is started through ``POOLTOOL_UNREAL_EXE`` exactly
as the real Unreal will be. It answers ``render_frames`` with synthetic frames whose
pixels are a known function of (frame, y, x, channel), so every output format can be
read back and compared pixel by pixel.
"""

from __future__ import annotations

import json
import math
import os
import stat
import sys
import zipfile
from pathlib import Path
from typing import Any

import numpy as np
import pytest
from PIL import Image

import pooltool as pt
from ptserver import frames, launch
from ptserver import protocol as P
from ptserver.trajectory import decode_shot, encode_shot
from tests.ptserver.fake_unreal_export import frame_pixels

FAKE = Path(__file__).with_name("fake_unreal_export.py")
SIZE = (23, 14)  # width, height
FPS = 12.0


@pytest.fixture(scope="module")
def simulated() -> pt.System:
    return pt.simulate(pt.System.example())


@pytest.fixture
def fake_unreal(tmp_path: Path, monkeypatch: pytest.MonkeyPatch) -> Path:
    """Point ``POOLTOOL_UNREAL_EXE`` at a wrapper that runs the fake with this Python

    Returns the path of the JSON log the fake writes.
    """
    if os.name == "nt":
        wrapper = tmp_path / "fake_unreal.cmd"
        wrapper.write_text(f'@"{sys.executable}" "{FAKE}" %*\r\n')
    else:
        wrapper = tmp_path / "fake_unreal.sh"
        wrapper.write_text(f'#!/bin/sh\nexec "{sys.executable}" "{FAKE}" "$@"\n')
        wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
    log = tmp_path / "fake_log.json"
    monkeypatch.setenv(launch.EXE_VARIABLE, str(wrapper))
    monkeypatch.delenv(launch.PROJECT_VARIABLE, raising=False)
    monkeypatch.setenv("FAKE_UNREAL_LOG", str(log))
    monkeypatch.setenv("FAKE_UNREAL_PART", "4")
    monkeypatch.delenv("FAKE_UNREAL_BEHAVIOUR", raising=False)
    return log


def expected_stack(count: int, gray: bool, size: tuple[int, int] = SIZE) -> Any:
    width, height = size
    stack = np.stack([frame_pixels(i, width, height, gray) for i in range(count)])
    return stack[..., 0] if gray else stack


def read_log(log: Path) -> dict[str, Any]:
    return json.loads(log.read_text(encoding="utf-8"))


# --- the codec -----------------------------------------------------------------------


def test_image_codec_round_trip():
    rgb = frame_pixels(3, 5, 4, gray=False)
    index, back = frames.decode_image(frames.encode_image(rgb, 3))
    assert index == 3 and back.shape == (4, 5, 3) and np.array_equal(back, rgb)
    gray2d = frame_pixels(0, 6, 2, gray=True)[..., 0]
    index, back = frames.decode_image(frames.encode_image(gray2d, 9))
    assert index == 9 and back.shape == (2, 6, 1)
    assert np.array_equal(back[..., 0], gray2d)


def test_expected_frame_count():
    assert frames.expected_frame_count(0.0, 30) == 1
    assert frames.expected_frame_count(1.0, 30) == 31
    assert frames.expected_frame_count(0.99, 30) == 30
    # An exact multiple of the frame time keeps its last frame
    assert frames.expected_frame_count(0.3, 10) == 4
    with pytest.raises(ValueError):
        frames.expected_frame_count(1.0, 0)


# --- render --------------------------------------------------------------------------


@pytest.mark.parametrize("gray", [False, True])
def test_render_returns_the_stack(simulated: pt.System, fake_unreal: Path, gray: bool):
    stack = frames.render(simulated, size=SIZE, fps=FPS, gray=gray)
    log = read_log(fake_unreal)
    count = math.floor(log["trajectory_t_end"] * FPS + 1e-9) + 1
    assert count > 8, "the example shot spans several 4-frame parts"
    assert stack.dtype == np.uint8
    assert stack.shape == (count, SIZE[1], SIZE[0]) + (() if gray else (3,))
    assert np.array_equal(stack, expected_stack(count, gray))
    # The trajectory covers the whole shot, and pocket drops may run past system.t
    # (CONTRACT 4.3), so the frames end with the last sample of any ball
    tracks = decode_shot(encode_shot(simulated)).balls.values()
    t_end = max(float(track.samples[-1, 0]) for track in tracks)
    assert log["trajectory_t_end"] == pytest.approx(t_end, abs=1e-6)
    assert log["trajectory_t_end"] >= simulated.t - 0.02


def test_unreal_gets_the_documented_command_line_and_request(
    simulated: pt.System, fake_unreal: Path
):
    frames.render(simulated, size=SIZE, fps=FPS, gray=True, hud=True)
    log = read_log(fake_unreal)
    assert log["argv"][0].startswith("-PtServer=ws://127.0.0.1:")
    assert "-PtMode=export" in log["argv"]
    request = log["request"]
    assert request["type"] == "render_frames"
    assert request["binary_follows"] == 1
    assert (request["width"], request["height"]) == SIZE
    assert request["fps"] == FPS
    assert request["gray"] is True and request["hud"] is True
    assert request["camera"] is None
    shot = request["shot"]
    assert shot["duration"] == pytest.approx(simulated.t)
    assert len(shot["events"]) == len(simulated.events)
    assert shot["table"]["w"] == pytest.approx(simulated.table.w)
    assert [b["id"] for b in shot["balls"]] == list(simulated.balls)
    assert shot["balls"][0]["radius"] == pytest.approx(
        next(iter(simulated.balls.values())).params.R
    )
    assert log["trajectory_balls"] == list(simulated.balls)


def test_one_frame_per_part(simulated: pt.System, fake_unreal: Path, monkeypatch):
    monkeypatch.setenv("FAKE_UNREAL_PART", "1")
    stack = frames.render(simulated, size=SIZE, fps=5.0)
    assert np.array_equal(stack, expected_stack(len(stack), False))


def test_everything_in_one_part(simulated: pt.System, fake_unreal: Path, monkeypatch):
    monkeypatch.setenv("FAKE_UNREAL_PART", "100000")
    stack = frames.render(simulated, size=SIZE, fps=5.0)
    assert np.array_equal(stack, expected_stack(len(stack), False))


# --- the formats ---------------------------------------------------------------------


def export(simulated: pt.System, path: Path, fmt: str, gray: bool) -> Path:
    return frames.export_frames(
        simulated, path, fmt, size=SIZE, fps=FPS, gray=gray, prefix="shot"
    )


@pytest.mark.parametrize("gray", [False, True])
def test_zip(simulated: pt.System, fake_unreal: Path, tmp_path: Path, gray: bool):
    from pooltool.ani.image.io import ImageZip

    out = export(simulated, tmp_path / "out" / "frames.zip", "zip", gray)
    back = ImageZip.read(out)
    assert np.array_equal(back, expected_stack(len(back), gray))
    with zipfile.ZipFile(out) as archive:
        names = sorted(archive.namelist())
    assert names[0] == "shot_000000.png" and len(names) == len(back)
    assert not (out.parent / "tmp").exists()


@pytest.mark.parametrize("gray", [False, True])
def test_dir(simulated: pt.System, fake_unreal: Path, tmp_path: Path, gray: bool):
    from pooltool.ani.image.io import ImageZip

    out = export(simulated, tmp_path / "images", "dir", gray)
    assert out.is_dir()
    back = ImageZip.read(out)
    assert np.array_equal(back, expected_stack(len(back), gray))


@pytest.mark.parametrize("gray", [False, True])
def test_hdf5(simulated: pt.System, fake_unreal: Path, tmp_path: Path, gray: bool):
    from pooltool.ani.image.io import HDF5Images

    out = export(simulated, tmp_path / "frames.h5", "hdf5", gray)
    back = HDF5Images.read(out)
    assert np.array_equal(back, expected_stack(len(back), gray))


@pytest.mark.parametrize("gray", [False, True])
def test_npy(simulated: pt.System, fake_unreal: Path, tmp_path: Path, gray: bool):
    from pooltool.ani.image.io import NpyImages

    out = export(simulated, tmp_path / "frames.npy", "npy", gray)
    back = NpyImages.read(out)
    assert np.array_equal(back, expected_stack(len(back), gray))


def test_npy_without_suffix_returns_the_real_name(
    simulated: pt.System, fake_unreal: Path, tmp_path: Path
):
    out = export(simulated, tmp_path / "frames", "npy", False)
    assert out.name == "frames.npy" and out.exists()


@pytest.mark.parametrize("gray", [False, True])
def test_gzip(simulated: pt.System, fake_unreal: Path, tmp_path: Path, gray: bool):
    from pooltool.ani.image.io import GzipArrayImages

    out = export(simulated, tmp_path / "frames.gz", "gzip", gray)
    flat = GzipArrayImages.read(out)  # the writer stores no shape
    expected = expected_stack(
        len(flat) // (SIZE[0] * SIZE[1] * (1 if gray else 3)), gray
    )
    assert flat.size == expected.size
    assert np.array_equal(flat.reshape(expected.shape), expected)


def test_gif_gray(simulated: pt.System, fake_unreal: Path, tmp_path: Path):
    out = export(simulated, tmp_path / "shot.gif", "gif", True)
    with Image.open(out) as gif:
        count = gif_frame_count(gif)
        assert gif.size == SIZE
        assert gif.info["loop"] == 0
        assert gif.info["duration"] == pytest.approx(1000 / FPS, abs=10)
        back = []
        for i in range(count):
            gif.seek(i)
            back.append(np.asarray(gif.convert("L")))
    expected = expected_stack(count, True)
    assert count == len(read_frames_expected(fake_unreal))
    assert np.array_equal(np.array(back), expected)


def test_gif_color(simulated: pt.System, fake_unreal: Path, tmp_path: Path):
    out = export(simulated, tmp_path / "shot.gif", "gif", False)
    with Image.open(out) as gif:
        assert gif_frame_count(gif) == len(read_frames_expected(fake_unreal))
        assert gif.size == SIZE
        gif.seek(gif_frame_count(gif) - 1)
        assert np.asarray(gif.convert("RGB")).shape == (SIZE[1], SIZE[0], 3)


def gif_frame_count(image: Image.Image) -> int:
    # n_frames exists on multi-frame formats only, so the stubs do not declare it
    return int(getattr(image, "n_frames", 1))


def read_frames_expected(log: Path) -> range:
    return range(math.floor(read_log(log)["trajectory_t_end"] * FPS + 1e-9) + 1)


# --- failures ------------------------------------------------------------------------


def test_bad_arguments_fail_before_unreal_starts(
    simulated: pt.System, fake_unreal: Path, tmp_path: Path
):
    with pytest.raises(ValueError, match="unknown format"):
        frames.export_frames(simulated, tmp_path / "x", "bmp")
    with pytest.raises(ValueError, match=r"\.zip"):
        frames.export_frames(simulated, tmp_path / "x.tar", "zip")
    with pytest.raises(ValueError, match=r"\.gif"):
        frames.export_frames(simulated, tmp_path / "x.png", "gif")
    with pytest.raises(ValueError, match="unknown image type"):
        frames.export_frames(simulated, tmp_path / "x.zip", "zip", ext="bmp")
    with pytest.raises(ValueError, match="positive"):
        frames.render(simulated, size=(0, 10))
    with pytest.raises(ValueError, match="not simulated|simulated"):
        frames.render(pt.System.example())
    assert not fake_unreal.exists(), "Unreal was never started"


def test_no_unreal_configured(simulated: pt.System, monkeypatch: pytest.MonkeyPatch):
    monkeypatch.delenv(launch.EXE_VARIABLE, raising=False)
    with pytest.raises(FileNotFoundError, match=launch.EXE_VARIABLE):
        frames.render(simulated, size=SIZE)


def test_unreal_answers_with_error(
    simulated: pt.System, fake_unreal: Path, monkeypatch
):
    monkeypatch.setenv("FAKE_UNREAL_BEHAVIOUR", "error")
    with pytest.raises(P.RemoteError, match="fake failure"):
        frames.render(simulated, size=SIZE, fps=FPS)


def test_unreal_exits_before_the_frames(
    simulated: pt.System, fake_unreal: Path, monkeypatch
):
    monkeypatch.setenv("FAKE_UNREAL_BEHAVIOUR", "die")
    with pytest.raises(RuntimeError, match="closed the connection after 0 of"):
        frames.render(simulated, size=SIZE, fps=FPS)


def test_unreal_never_connects(
    simulated: pt.System, tmp_path: Path, monkeypatch: pytest.MonkeyPatch
):
    # An "Unreal" that exits at once without connecting
    if os.name == "nt":
        wrapper = tmp_path / "quit.cmd"
        wrapper.write_text("@exit /b 7\r\n")
    else:
        wrapper = tmp_path / "quit.sh"
        wrapper.write_text("#!/bin/sh\nexit 7\n")
        wrapper.chmod(wrapper.stat().st_mode | stat.S_IXUSR)
    monkeypatch.setenv(launch.EXE_VARIABLE, str(wrapper))
    with pytest.raises(RuntimeError, match="exited with code 7 before it connected"):
        frames.render(simulated, size=SIZE, fps=FPS)


@pytest.mark.parametrize(
    ("behaviour", "message"),
    [
        ("short", "expected"),
        ("wrong_size", "has shape"),
        ("wrong_index", "where image 1 was due"),
    ],
)
def test_malformed_answers_are_rejected(
    simulated: pt.System, fake_unreal: Path, monkeypatch, behaviour: str, message: str
):
    monkeypatch.setenv("FAKE_UNREAL_BEHAVIOUR", behaviour)
    with pytest.raises(ValueError, match=message):
        frames.render(simulated, size=SIZE, fps=FPS)
