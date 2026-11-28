"""Write the protocol samples the Unreal tests and the mock link read.

Usage, from the repository root (``ue/tools/make_protocol_samples.ps1`` does this)::

    python ue/tools/make_protocol_samples.py [--out ue/fixtures/protocol]

It writes two files into the output folder:

``messages.txt``
    One protocol message per line, ``<kind> <JSON text>``, every message type of
    CONTRACT.md 3.3 at least once, with the optional fields wave A added. Most come from
    a real conversation with a game server started here (``hello`` .. ``state`` after a
    ``shoot``, ``replay``, ``place_cue_ball``, ``call_shot``, a resume with
    ``session``, errors), ``show`` and ``render_frames`` from ptserver's own builders
    (``viewer.show_message``, the ``render_frames`` fields of ``frames.render``), and
    ``frames`` / ``ack`` as Unreal sends them. The Unreal test
    ``PoolToolUE.Core.Protocol.RoundTrip`` reads each with the matching struct, writes
    it back and requires the same JSON.

``mock_game.json``
    What ``FPtMockLink`` answers in game mode: the server's real ``welcome`` and, per
    game type, a real ``state`` (answer to ``new_game``, with the table) whose balls
    are the start of the golden shot the mock replays for that game type
    (``ue/fixtures/<shot>.json`` and ``.pttr``).

Rerun it when the protocol, the table geometry or the golden fixtures change. Racks and
session ids differ between runs; the tests do not depend on them.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from pathlib import Path
from typing import Any

REPO = Path(__file__).resolve().parents[2]
DEFAULT_OUT = REPO / "ue" / "fixtures" / "protocol"

# The game type -> golden shot the mock link replays (ue/fixtures/<name>.*); eight-ball
# has no fixture of its own and plays the pool shot on the same table.
MOCK_SHOTS = {
    "EIGHTBALL": "pool_pot",
    "NINEBALL": "pool_pot",
    "THREECUSHION": "threecushion_spin",
    "SNOOKER": "snooker_pot",
    "SUMTOTHREE": "sumtothree_draw",
}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args(argv)

    with tempfile.TemporaryDirectory(prefix="pt_samples_") as sessions:
        # Sessions go to a temporary folder (a resume needs them), never to the user's.
        os.environ["POOLTOOL_SESSION_DIR"] = sessions
        messages, welcome = conversation()
    messages += viewer_and_export_messages()
    mock = mock_game(welcome)

    out: Path = args.out
    out.mkdir(parents=True, exist_ok=True)
    lines = [f"{kind} {text}" for kind, text in messages]
    (out / "messages.txt").write_text("\n".join(lines) + "\n", "utf-8")
    (out / "mock_game.json").write_text(json.dumps(mock, indent=1) + "\n", "utf-8")
    kinds = sorted({kind for kind, _ in messages})
    print(f"{len(messages)} messages ({', '.join(kinds)}) and mock_game.json in {out}")
    return 0


def conversation() -> tuple[list[tuple[str, str]], dict[str, Any]]:
    """A game played against a real server: every message as sent on the wire"""
    from websockets.sync.client import connect

    from ptserver import protocol as P
    from ptserver.server import serve_in_background

    messages: list[tuple[str, str]] = []
    next_id = 0

    def request(ws: Any, kind: str, **fields: Any) -> None:
        nonlocal next_id
        next_id += 1
        text = P.encode(P.make(kind, id=next_id, **fields))
        messages.append((kind, text))
        ws.send(text)

    def receive(ws: Any, timeout: float = 60) -> dict[str, Any]:
        while True:
            data = ws.recv(timeout=timeout)
            if isinstance(data, bytes):
                continue  # trajectory frames: the golden fixtures cover them
            message = json.loads(data)
            messages.append((label(message), data))
            return message

    with serve_in_background(P.Mode.GAME, warmup=lambda: None) as bg:
        with connect(bg.url, max_size=None) as ws:
            request(
                ws, "hello", protocol=1, mode="game", client="make_protocol_samples"
            )
            welcome = receive(ws)
            request(
                ws,
                "new_game",
                game_type="NINEBALL",
                table=None,
                players=[{"name": "Ann"}, {"name": "Bob"}],
                enforce_rules=True,
                three_dimensional=False,
                cue_collision=True,
            )
            state = receive(ws)
            session = state["session"]
            request(ws, "place_cue_ball", ball=None, pos=[0.5, 0.4])
            receive(ws)  # ack, or error when the break has no ball in hand
            request(ws, "call_shot", ball="1", pocket="lb")
            receive(ws)  # error not_allowed: nine-ball needs no call
            request(
                ws, "shoot", V0=4.0, phi=90.0, theta=0.0, a=0.05, b=0.1, cue_ball=None
            )
            receive(ws)
            receive(ws)
            request(ws, "replay", shot_index=0)
            receive(ws)
            request(ws, "replay", shot_index=99)
            receive(ws)
            text = P.encode({"type": "no_such_message", "id": 99})
            ws.send(text)
            receive(ws)
        # A second connection resumes the session (CONTRACT.md 3.3, "Sessions")
        with connect(bg.url, max_size=None) as ws:
            request(ws, "hello", protocol=1, mode="game", session=session)
            receive(ws)
            receive(ws)
    # place_cue_ball with an ack: three-cushion has no ball in hand, so ask a game
    # without rules, where every ball may be placed
    with (
        serve_in_background(P.Mode.GAME, warmup=lambda: None) as bg,
        connect(bg.url, max_size=None) as ws,
    ):
        request(ws, "hello", protocol=1, mode="game")
        receive(ws)
        request(ws, "new_game", game_type="THREECUSHION", table=None, players=None)
        receive(ws)
        request(ws, "place_cue_ball", ball="white", pos=[0.71, 0.7])
        receive(ws)
        request(ws, "place_cue_ball", ball="white", pos=[-1.0, 0.7])
        receive(ws)
    # A call_shot ack needs a game that requires calls at a random point of a rack;
    # viewer_and_export_messages adds two built after the contract instead.
    return messages, welcome


def label(message: dict[str, Any]) -> str:
    """The message kind; acks are told apart by the request they answer"""
    if message["type"] == "ack" and "ok" in message:
        return "place_cue_ball_ack" if "pos" in message else "call_shot_ack"
    return str(message["type"])


def viewer_and_export_messages() -> list[tuple[str, str]]:
    """``show``, ``render_frames``, ``ready``, ``frames``, ``ack`` and a call_shot ack"""
    import pooltool as pt
    from ptserver import protocol as P
    from ptserver.frames import _shot_with_scene  # pyright: ignore[reportPrivateUsage]
    from ptserver.trajectory import build_fixture_system, fixture_specs
    from ptserver.viewer import show_message

    specs = {spec.name: spec for spec in fixture_specs()}

    camera = {
        "position": [0.71, -1.2, 1.6],
        "look_at": [0.71, 1.42, 0.0],
        "up": [0.0, 1.0, 0.0],
        "fov": 46.5,
    }
    carom = build_fixture_system(specs["threecushion_spin"])
    pool = build_fixture_system(specs["pool_pot"])
    show, _ = show_message(
        [carom, pool], title="two shots", camera_state=camera, parallel=True
    )
    show_single, _ = show_message(pt.System.example(), title=None)
    render = P.make(
        P.MsgType.RENDER_FRAMES,
        id=1,
        binary_follows=1,
        shot=_shot_with_scene(carom, 0.01),
        width=230,
        height=144,
        fps=30.0,
        camera=camera,
        gray=False,
        hud=False,
    )
    return [
        ("show", P.encode({**show, "id": 1})),
        ("show", P.encode({**show_single, "id": 2})),
        ("render_frames", P.encode(render)),
        ("ready", P.encode(P.make(P.MsgType.READY))),
        ("ack", P.encode(P.make(P.MsgType.ACK, re=1))),
        (
            "frames",
            P.encode(
                P.make(P.MsgType.FRAMES, re=1, count=2, binary_follows=2, more=True)
            ),
        ),
        ("frames", P.encode(P.make(P.MsgType.FRAMES, re=1, count=0))),
        (
            "call_shot_ack",
            P.encode(
                P.make(
                    P.MsgType.ACK, re=4, ok=False, reason="ball 3 is not a legal target"
                )
            ),
        ),
        ("call_shot_ack", P.encode(P.make(P.MsgType.ACK, re=5, ok=True, reason=""))),
    ]


def mock_game(welcome: dict[str, Any]) -> dict[str, Any]:
    """The mock link's answers: welcome, and per game type a state and its shot"""
    from pooltool.game.datatypes import GameType
    from pooltool.objects.table.collection import TableName
    from ptserver.game import Match
    from ptserver.trajectory import build_fixture_system, decode_shot, fixture_specs

    specs = {spec.name: spec for spec in fixture_specs()}

    welcome = {key: value for key, value in welcome.items() if key not in ("re",)}
    states: dict[str, Any] = {}
    for game_type, shot_name in MOCK_SHOTS.items():
        spec = specs[shot_name]
        match = Match(
            GameType[game_type], TableName[spec.table], players=_players(game_type)
        )
        state = match.state(with_table=True)
        system = build_fixture_system(spec)
        frame = decode_shot(
            (REPO / "ue" / "fixtures" / f"{shot_name}.pttr").read_bytes()
        )
        balls = []
        for ball_id, track in frame.balls.items():
            ball = system.balls[ball_id]
            balls.append(
                {
                    "id": ball_id,
                    "pos": [float(v) for v in track.samples[0, 1:4]],
                    "motion": 0,
                    "on_table": True,
                    "radius": float(ball.params.R),
                    "ball_set": ball.ballset.name if ball.ballset is not None else None,
                }
            )
        state.update(
            balls=balls,
            cue_ball=spec.cue_ball,
            ball_in_hand="NONE",
            movable=None,
            cueable=None,
            legal_targets=[b["id"] for b in balls if b["id"] != spec.cue_ball],
            call_shot=False,
            ball_call=None,
            pocket_call=None,
            session=f"mock-{game_type.lower()}",
        )
        states[game_type] = {"type": "state", **state}
    return {
        "about": "Canned answers of FPtMockLink, written by ue/tools/make_protocol_samples.py",
        "welcome": {
            "type": "welcome",
            **{k: v for k, v in welcome.items() if k != "type"},
        },
        "shots": MOCK_SHOTS,
        "states": states,
    }


def _players(game_type: str) -> list[str]:
    return ["Player 1", "Player 2"]


if __name__ == "__main__":
    sys.exit(main())
