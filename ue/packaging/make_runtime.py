"""Assemble the bundled Python runtime of the packaged game (C10).

Run with the Python of a development environment that has pooltool's dependencies and
websockets installed (the repository's .venv); it copies, with no download and no pip:

* the base Python of that environment (``sys.base_prefix``): the interpreter, its DLLs
  and standard library, without tkinter, IDLE, tests and the like, with its LICENSE.txt;
* the third-party packages the server needs: the closure of pooltool's dependencies and
  ptserver's (``ptserver/requirements.txt``) read from the installed metadata, minus
  Panda3D, its helpers and every test, lint or notebook tool that may live in the same
  environment; each keeps the licence files of its ``.dist-info``;
* the sources of ``pooltool`` and ``ptserver`` from this repository, minus the models the
  server never reads (cue, room, menu, HUD, textures, Blender files);
* ``tools/pt_runtime_tool.py``, the check and the numba cache warm-up.

Layout of the output folder (``PtRuntime`` in a packaged game)::

    python/            python.exe, python313.dll, DLLs/, Lib/, Lib/site-packages/, python313._pth
    app/               pooltool/, ptserver/   (on sys.path through the ._pth file)
    tools/             pt_runtime_tool.py
    warm_numba_cache.cmd   one server start that fills the numba cache (for an installer)
    runtime.json       what was bundled, from where, how big

The ``._pth`` file makes the interpreter ignore PYTHONPATH, the registry and user site
packages, so the bundle runs the same whatever is installed on the machine.

    python ue/packaging/make_runtime.py [--out DIR] [--no-compile]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from importlib import metadata
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
DEFAULT_OUT = Path(__file__).resolve().parent / "runtime"

# Distributions the server needs, by name. Their own requirements are followed.
ROOT_DISTRIBUTIONS = [
    "attrs",
    "cattrs",
    "click",
    "h11",
    "h5py",
    "llvmlite",
    "msgpack",
    "msgpack-numpy",
    "numba",
    "numpy",
    "pillow",
    "pyyaml",
    "rich",
    "scipy",
    "websockets",
]
# Requirements never followed: the interface (Panda3D and its helpers) and platform extras.
NEVER = {"panda3d", "panda3d-gltf", "panda3d-simplepbr"}

# Folders left out of every copied package (tests and documentation, not code the server runs).
SKIP_DIR_NAMES = {"__pycache__", "tests", "test", "testing_data", "_testing", "doc", "docs"}
SKIP_SUFFIXES = {".pyc", ".pyo", ".pyi", ".h", ".hpp", ".lib", ".c", ".cpp", ".pxd", ".pyx", ".f90", ".a"}

# Of the standard library and DLLs.
STDLIB_SKIP_DIRS = {
    "site-packages",
    "test",
    "tests",
    "idlelib",
    "tkinter",
    "turtledemo",
    "ensurepip",
    "lib2to3",
    "venv",
    "pydoc_data",
    "__pycache__",
}
STDLIB_SKIP_FILES = {"turtle.py"}
DLL_SKIP = ("_tkinter", "tcl", "tk", "_test", "_ctypes_test", "xxlimited", "winsound")
ROOT_FILES = ["python.exe", "python3.dll", "vcruntime140.dll", "vcruntime140_1.dll", "LICENSE.txt"]
# Of a distribution's .dist-info: what importlib.metadata reads, and its licence files (the
# packaged game is handed on, and most of these licences ask for their text to go with it).
DIST_INFO_KEEP = {"METADATA", "WHEEL", "entry_points.txt", "top_level.txt", "INSTALLER"}
LICENCE_NAME = re.compile(r"(?i)^(licen[cs]e|copying|notice|authors)")

# Of pooltool: the server reads table .glb models and the ball set folders (names and
# conversion files). Everything else under models/ and the logos is for the Panda3D front end.
POOLTOOL_SKIP_PATHS = [
    "models/room",
    "models/cue",
    "models/menu",
    "models/hud",
    "models/checkerboard.png",
    "logo",
]
POOLTOOL_SKIP_SUFFIXES = {".blend", ".blend1", ".png", ".jpg", ".jpeg", ".exr", ".svg", ".egg", ".bam"}
POOLTOOL_SKIP_DIRS = {"__pycache__", "fabric_1k", "wood_1k", "wood_2k"}


def normalize(name: str) -> str:
    return re.sub(r"[-_.]+", "-", name).lower()


def requirement_name(requirement: str) -> str:
    return re.split(r"[\s;<>=!~\[(]", requirement, maxsplit=1)[0]


def wanted_requirement(requirement: str) -> bool:
    """False for extras and for markers that exclude Windows."""
    if ";" not in requirement:
        return True
    marker = requirement.split(";", 1)[1]
    if "extra" in marker:
        return False
    env = {
        "sys_platform": "win32",
        "platform_system": "Windows",
        "os_name": "nt",
        "implementation_name": "cpython",
        "platform_python_implementation": "CPython",
        "python_version": "{}.{}".format(*sys.version_info[:2]),
        "python_full_version": "{}.{}.{}".format(*sys.version_info[:3]),
        "platform_machine": "AMD64",
    }
    try:
        from packaging.markers import Marker  # type: ignore[import-not-found]

        return Marker(marker).evaluate(env)
    except ImportError:
        return True


def distribution_closure() -> dict[str, metadata.Distribution]:
    found: dict[str, metadata.Distribution] = {}
    todo = list(ROOT_DISTRIBUTIONS)
    while todo:
        name = todo.pop()
        key = normalize(name)
        if key in found or key in NEVER:
            continue
        try:
            dist = metadata.distribution(name)
        except metadata.PackageNotFoundError:
            if key in ("exceptiongroup", "tomli", "typing-extensions"):
                continue
            raise SystemExit(f"required distribution {name!r} is not installed in this environment")
        found[key] = dist
        for requirement in dist.requires or []:
            if wanted_requirement(requirement):
                todo.append(requirement_name(requirement))
    return found


def is_skipped_in_package(parts: tuple[str, ...]) -> bool:
    if any(part in SKIP_DIR_NAMES for part in parts[:-1]):
        return True
    return Path(parts[-1]).suffix in SKIP_SUFFIXES


def copy_file(source: Path, target: Path) -> int:
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, target)
    return target.stat().st_size


def copy_distribution(dist: metadata.Distribution, site: Path, target_site: Path) -> tuple[int, int]:
    """Copy the files a distribution's RECORD lists. Returns (files, bytes)."""
    files = size = 0
    for entry in dist.files or []:
        parts = tuple(entry.parts)
        if ".." in parts or parts[0] == "__pycache__":
            continue  # scripts in ../../Scripts and the like
        in_dist_info = parts[0].endswith(".dist-info")
        if in_dist_info:
            licence = (len(parts) > 2 and parts[1] == "licenses") or LICENCE_NAME.match(parts[-1])
            if parts[-1] not in DIST_INFO_KEEP and not licence:
                continue
        elif is_skipped_in_package(parts):
            continue
        source = site / Path(*parts)
        if not source.is_file():
            continue
        size += copy_file(source, target_site / Path(*parts))
        files += 1
    return files, size


def copy_base_python(base: Path, python_dir: Path) -> tuple[int, int]:
    files = size = 0
    for name in ROOT_FILES:
        source = base / name
        if source.is_file():
            size += copy_file(source, python_dir / name)
            files += 1
    for dll in sorted(base.glob("python3*.dll")):
        size += copy_file(dll, python_dir / dll.name)
        files += 1
    for source in sorted((base / "DLLs").iterdir()):
        stem = source.name.lower()
        if stem.startswith(DLL_SKIP) or source.suffix.lower() not in (".pyd", ".dll"):
            continue
        size += copy_file(source, python_dir / "DLLs" / source.name)
        files += 1
    for source in sorted((base / "Lib").rglob("*")):
        if not source.is_file():
            continue
        relative = source.relative_to(base / "Lib")
        if any(part in STDLIB_SKIP_DIRS for part in relative.parts[:-1]) or relative.name in STDLIB_SKIP_FILES:
            continue
        if source.suffix in (".pyc", ".pyo"):
            continue
        size += copy_file(source, python_dir / "Lib" / relative)
        files += 1
    return files, size


def copy_sources(out_app: Path) -> tuple[int, int]:
    files = size = 0
    for package in ("ptserver", "pooltool"):
        root = REPO / package
        for source in sorted(root.rglob("*")):
            if not source.is_file():
                continue
            relative = source.relative_to(root)
            posix = relative.as_posix()
            if any(part in POOLTOOL_SKIP_DIRS for part in relative.parts[:-1]):
                continue
            if package == "pooltool":
                if any(posix == p or posix.startswith(p + "/") for p in POOLTOOL_SKIP_PATHS):
                    continue
                if source.suffix in POOLTOOL_SKIP_SUFFIXES:
                    continue
                if relative.name.startswith("test_") or "settings.local" in relative.name:
                    continue
            if source.suffix in (".pyc", ".pyo"):
                continue
            size += copy_file(source, out_app / package / relative)
            files += 1
    return files, size


def tree_size(path: Path) -> tuple[int, int]:
    files = size = 0
    for item in path.rglob("*"):
        if item.is_file():
            files += 1
            size += item.stat().st_size
    return files, size


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT, help="output folder (replaced)")
    parser.add_argument("--no-compile", action="store_true", help="skip byte-compiling the bundle")
    args = parser.parse_args()

    started = time.perf_counter()
    out: Path = args.out.resolve()
    if out.exists():
        shutil.rmtree(out)
    python_dir = out / "python"
    app_dir = out / "app"
    site = Path(metadata.distribution("numpy").locate_file("")).resolve()
    base = Path(sys.base_prefix)
    version = f"{sys.version_info.major}{sys.version_info.minor}"
    if not (base / "python.exe").is_file():
        raise SystemExit(f"{base} does not hold python.exe: run this with a Windows CPython environment")

    report: dict[str, object] = {
        "python_version": sys.version.split()[0],
        "made_by": "ue/packaging/make_runtime.py",
        "distributions": {},
    }
    print(f"runtime: base Python {sys.version.split()[0]}")
    files, size = copy_base_python(base, python_dir)
    print(f"runtime: interpreter and standard library: {files} files, {size / 1e6:.1f} MB")

    target_site = python_dir / "Lib" / "site-packages"
    target_site.mkdir(parents=True, exist_ok=True)
    closure = distribution_closure()
    distributions: dict[str, str] = {}
    for key in sorted(closure):
        dist = closure[key]
        files, size = copy_distribution(dist, site, target_site)
        distributions[dist.metadata["Name"]] = dist.version
        print(f"runtime: {dist.metadata['Name']} {dist.version}: {files} files, {size / 1e6:.1f} MB")
    report["distributions"] = distributions

    # pooltool's own metadata (pooltool.__version__ reads it); the environment's copy is an
    # editable install, so write the one file that matters instead of copying its record.
    pooltool_dist = metadata.distribution("pooltool-billiards")
    dist_info = target_site / f"pooltool_billiards-{pooltool_dist.version}.dist-info"
    dist_info.mkdir(parents=True, exist_ok=True)
    (dist_info / "METADATA").write_text(
        f"Metadata-Version: 2.1\nName: pooltool-billiards\nVersion: {pooltool_dist.version}\n", encoding="utf-8"
    )
    shutil.copy2(REPO / "LICENSE.txt", dist_info / "LICENSE.txt")

    files, size = copy_sources(app_dir)
    print(f"runtime: pooltool and ptserver sources: {files} files, {size / 1e6:.1f} MB")

    tools = out / "tools"
    tools.mkdir(parents=True, exist_ok=True)
    shutil.copy2(Path(__file__).resolve().parent / "pt_runtime_tool.py", tools / "pt_runtime_tool.py")

    warm_cmd = [
        "@echo off",
        r"rem Fills the numba cache (%LOCALAPPDATA%\pt\nc) for this installation: one server start, about 30 s.",
        r'"%~dp0python\python.exe" "%~dp0tools\pt_runtime_tool.py" warm %*',
    ]
    (out / "warm_numba_cache.cmd").write_text("\r\n".join(warm_cmd) + "\r\n", encoding="ascii")

    (python_dir / f"python{version}._pth").write_text(
        "Lib\nDLLs\nLib\\site-packages\n..\\app\n", encoding="utf-8"
    )

    if not args.no_compile:
        # unchecked hashes: the .pyc files stay valid however the folder is copied or unpacked.
        compile_started = time.perf_counter()
        subprocess.run(
            [
                str(python_dir / "python.exe"),
                "-m",
                "compileall",
                "-q",
                "-j",
                "0",
                "--invalidation-mode",
                "unchecked-hash",
                str(python_dir / "Lib"),
                str(app_dir),
            ],
            check=True,
            env={**os.environ, "PYTHONNOUSERSITE": "1"},
        )
        print(f"runtime: byte-compiled in {time.perf_counter() - compile_started:.1f} s")

    total_files, total_size = tree_size(out)
    report["files"] = total_files
    report["bytes"] = total_size
    report["seconds"] = round(time.perf_counter() - started, 1)
    (out / "runtime.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"runtime: {out}: {total_files} files, {total_size / 1e6:.1f} MB in {report['seconds']} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
