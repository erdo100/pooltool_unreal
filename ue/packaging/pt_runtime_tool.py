"""Check and warm up the bundled Python runtime (C10). Copied into the bundle as
``tools/pt_runtime_tool.py`` and run by the bundle's own interpreter::

    PtRuntime\\python\\python.exe PtRuntime\\tools\\pt_runtime_tool.py check
    PtRuntime\\python\\python.exe PtRuntime\\tools\\pt_runtime_tool.py warm

``check`` starts ``python -m ptserver --once`` the way the game does, reads the
``PTSERVER_PORT=`` line, says ``hello`` and plays one shot of every game type, and makes
sure Panda3D and the development tools are not in the bundle. ``warm`` does the same with
one ``hello`` only and waits for ``ready``: the server's warm-up fills the numba cache
(``--numba-cache-dir``, default ``%LOCALAPPDATA%\\pt\\nc`` like the game's), so the first
game after an installation does not wait for compilation. The cache is keyed by the
location of the sources: run ``warm`` where the game is installed (the installer's job).

Only the standard library and ``websockets`` (bundled) are used.
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
APP = ROOT / "app"
# Must not be importable from the bundle.
FORBIDDEN = [
    "panda3d",
    "direct",
    "pytest",
    "ruff",
    "pyright",
    "IPython",
    "jupyter",
    "matplotlib",
]


def default_numba_dir() -> str:
    return os.path.join(os.environ.get("LOCALAPPDATA", str(ROOT)), "pt", "nc")


class Server:
    """``python -m ptserver --once`` as a child of this process."""

    def __init__(
        self, numba_dir: str, session_dir: str, log_file: str, extra: list[str]
    ) -> None:
        env = dict(os.environ)
        env["PYTHONNOUSERSITE"] = "1"
        env.pop("PYTHONPATH", None)
        command = [
            sys.executable,
            "-m",
            "ptserver",
            "--once",
            "--numba-cache-dir",
            numba_dir,
            "--session-dir",
            session_dir,
            "--log-file",
            log_file,
            *extra,
        ]
        self.started = time.perf_counter()
        self.process = subprocess.Popen(
            command,
            cwd=str(APP),
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        assert self.process.stdout is not None
        deadline = time.monotonic() + 60
        self.port = 0
        while time.monotonic() < deadline:
            line = self.process.stdout.readline()
            if not line:
                break
            if line.startswith("PTSERVER_PORT="):
                self.port = int(line.split("=", 1)[1])
                break
        self.port_seconds = time.perf_counter() - self.started
        if not self.port:
            self.stop()
            raise SystemExit(f"FAIL: no PTSERVER_PORT line (see {log_file})")

    def stop(self) -> int | None:
        if self.process.poll() is None:
            try:
                self.process.wait(timeout=20)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
        return self.process.returncode


class Client:
    def __init__(self, port: int) -> None:
        from websockets.sync.client import connect

        # connect() is a context manager in recent websockets: enter it by hand.
        self._connection = connect(
            f"ws://127.0.0.1:{port}", compression=None, max_size=2**28
        )
        self.socket = self._connection.__enter__()
        self.next_id = 1

    def request(self, message: dict) -> list:
        """Send a request; return its answer and the events that came before it ended."""
        message = {**message, "id": self.next_id}
        self.next_id += 1
        self.socket.send(json.dumps(message))
        received: list = []
        while True:
            raw = self.socket.recv(timeout=120)
            if isinstance(raw, bytes):
                received.append(raw)
                continue
            data = json.loads(raw)
            received.append(data)
            if data.get("re") == message["id"] and not data.get("binary_follows"):
                return received
            if data.get("re") == message["id"]:
                for _ in range(int(data["binary_follows"])):
                    received.append(self.socket.recv(timeout=120))
                return received

    def wait_for(self, type_: str, timeout: float) -> dict | None:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                raw = self.socket.recv(timeout=max(0.1, deadline - time.monotonic()))
            except TimeoutError:
                return None
            if isinstance(raw, str) and json.loads(raw).get("type") == type_:
                return json.loads(raw)
        return None

    def close(self) -> None:
        self._connection.__exit__(None, None, None)


def check_imports(work: Path) -> list[str]:
    """What must not be in the bundle, and what must load, tested in a fresh interpreter."""
    problems = []
    # `import pooltool` creates its settings folder: never the shared ~/.config/pooltool.
    env = {
        **os.environ,
        "PYTHONNOUSERSITE": "1",
        "POOLTOOL_CONFIG_DIR": str(work / "pooltool_config"),
    }
    env.pop("PYTHONPATH", None)
    code = (
        "import importlib.util, sys\n"
        f"found = [m for m in {FORBIDDEN!r} if importlib.util.find_spec(m) is not None]\n"
        "print(','.join(found))\n"
        "import numpy, scipy, numba, llvmlite, h5py, PIL, msgpack, attrs, cattrs, yaml, rich, click, h11, websockets\n"
        "import pooltool, ptserver\n"
        "bad = sorted(m for m in sys.modules if m.split('.')[0] in ('panda3d', 'direct'))\n"
        "print(','.join(bad))\n"
        "print(pooltool.__version__, ptserver.__version__)\n"
    )
    result = subprocess.run(
        [sys.executable, "-c", code],
        cwd=str(APP),
        env=env,
        capture_output=True,
        text=True,
        timeout=300,
        check=False,
    )
    if result.returncode != 0:
        return [f"import failed: {result.stderr.strip().splitlines()[-1:]}"]
    lines = result.stdout.splitlines()
    if lines[0]:
        problems.append(f"importable but must not be bundled: {lines[0]}")
    if lines[1]:
        problems.append(f"import pooltool loaded Panda3D modules: {lines[1]}")
    print(f"check: imports ok, pooltool/ptserver {lines[2]}")
    return problems


def check(args: argparse.Namespace) -> int:
    work = Path(args.work_dir)
    work.mkdir(parents=True, exist_ok=True)
    problems = check_imports(work)
    server = Server(
        args.numba_cache_dir, str(work / "sessions"), str(work / "ptserver.log"), []
    )
    print(f"check: PTSERVER_PORT={server.port} after {server.port_seconds:.2f} s")
    client = Client(server.port)
    try:
        answer = client.request(
            {
                "type": "hello",
                "protocol": 1,
                "mode": "game",
                "client": "pt_runtime_tool",
            }
        )[-1]
        if answer.get("type") != "welcome":
            problems.append(f"hello answered {answer.get('type')}")
        else:
            game_types = answer["game_types"]
            print(
                f"check: welcome from pooltool {answer['pooltool_version']}, ready={answer['ready']}, {game_types}"
            )
            if len(answer.get("table_geometries", {})) < 4:
                problems.append("welcome lists fewer than 4 table geometries")
            for game_type in game_types:
                state = client.request({"type": "new_game", "game_type": game_type})[-1]
                if state.get("type") != "state":
                    problems.append(f"new_game {game_type}: {state}")
                    continue
                shot = client.request(
                    {"type": "shoot", "V0": 2.5, "phi": 30, "theta": 0, "a": 0, "b": 0}
                )
                kinds = [m["type"] for m in shot if isinstance(m, dict)]
                if "shot" not in kinds or not any(isinstance(m, bytes) for m in shot):
                    problems.append(f"shoot {game_type}: answered {kinds}")
                else:
                    print(f"check: {game_type}: new_game and one shot ok")
    finally:
        client.close()
    code = server.stop()
    print(f"check: server exited with {code} after the client left")
    if code != 0:
        problems.append(f"server exit code {code}")
    for problem in problems:
        print(f"FAIL: {problem}")
    if not problems:
        print("check: PASS")
    return 1 if problems else 0


def warm(args: argparse.Namespace) -> int:
    work = Path(args.work_dir)
    work.mkdir(parents=True, exist_ok=True)
    server = Server(
        args.numba_cache_dir, str(work / "sessions"), str(work / "ptserver.log"), []
    )
    client = Client(server.port)
    try:
        answer = client.request(
            {
                "type": "hello",
                "protocol": 1,
                "mode": "game",
                "client": "pt_runtime_tool warm",
            }
        )[-1]
        if answer.get("type") != "welcome":
            print(f"FAIL: hello answered {answer}")
            return 1
        if not answer["ready"] and client.wait_for("ready", args.timeout) is None:
            print(
                f"FAIL: no ready within {args.timeout} s (see {work / 'ptserver.log'})"
            )
            return 1
    finally:
        client.close()
    server.stop()
    print(
        f"warm: numba cache {args.numba_cache_dir} filled in {time.perf_counter() - server.started:.1f} s"
    )
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("command", choices=["check", "warm"])
    parser.add_argument("--numba-cache-dir", default=default_numba_dir())
    parser.add_argument(
        "--work-dir", default=str(Path(os.environ.get("TEMP", ".")) / "pt_runtime_tool")
    )
    parser.add_argument(
        "--timeout", type=float, default=300, help="seconds to wait for the warm-up"
    )
    args = parser.parse_args()
    return {"check": check, "warm": warm}[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
