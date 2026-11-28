"""The recorded protocol samples still match what today's ptserver sends (wave E, E3.7).

``ue/fixtures/protocol/messages.txt`` and ``mock_game.json`` are recorded from a live
server by ``ue/tools/make_protocol_samples.py``; the Unreal tests parse them
(``PoolToolUE.Core.Protocol.RoundTrip``) and ``FPtMockLink`` answers with them in every
mock-based test. If the server changes a message and the samples are not recorded again,
those tests keep passing against the old shape while the game fails against the real
server. This test records them again and compares their shape: the kinds of messages,
and for each the set of keys (recursively). Values that change from run to run (session
ids, racks, positions) are not compared.
"""

from __future__ import annotations

import importlib.util
import json
from collections import defaultdict
from pathlib import Path
from typing import Any

import pytest

REPO = Path(__file__).resolve().parents[2]
COMMITTED = REPO / "ue" / "fixtures" / "protocol"
TOOL = REPO / "ue" / "tools" / "make_protocol_samples.py"
RERUN = "rerun ue/tools/make_protocol_samples.py and commit ue/fixtures/protocol"


def key_paths(value: Any, prefix: str = "") -> set[str]:
    """Every key path of a JSON value: ``a``, ``a.b``, ``a[].c``; dict keys that are ids
    (game types, table names) are kept, since the shape of the welcome depends on them"""
    paths: set[str] = set()
    if isinstance(value, dict):
        for key, item in value.items():
            path = f"{prefix}.{key}" if prefix else str(key)
            paths.add(path)
            paths |= key_paths(item, path)
    elif isinstance(value, list):
        for item in value:
            paths |= key_paths(item, f"{prefix}[]")
    return paths


def read_messages(path: Path) -> dict[str, set[str]]:
    shapes: dict[str, set[str]] = defaultdict(set)
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        kind, text = line.split(" ", 1)
        shapes[kind] |= key_paths(json.loads(text))
    return dict(shapes)


@pytest.fixture(scope="module")
def fresh(tmp_path_factory: pytest.TempPathFactory) -> Path:
    spec = importlib.util.spec_from_file_location("make_protocol_samples", TOOL)
    assert spec is not None and spec.loader is not None
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    out = tmp_path_factory.mktemp("samples")
    assert tool.main(["--out", str(out)]) == 0
    return out


def test_samples_match_a_fresh_recording(fresh: Path):
    committed = read_messages(COMMITTED / "messages.txt")
    recorded = read_messages(fresh / "messages.txt")
    assert sorted(recorded) == sorted(committed), f"other message kinds: {RERUN}"
    for kind in committed:
        missing = committed[kind] - recorded[kind]
        added = recorded[kind] - committed[kind]
        assert not missing and not added, (
            f"'{kind}' changed shape (gone: {sorted(missing)}, new: {sorted(added)}): {RERUN}"
        )


def test_mock_game_matches_a_fresh_recording(fresh: Path):
    committed = json.loads((COMMITTED / "mock_game.json").read_text(encoding="utf-8"))
    recorded = json.loads((fresh / "mock_game.json").read_text(encoding="utf-8"))
    assert sorted(recorded) == sorted(committed), RERUN
    assert recorded["welcome"]["game_types"] == committed["welcome"]["game_types"], (
        RERUN
    )
    assert key_paths(recorded["welcome"]) == key_paths(committed["welcome"]), RERUN
    for section in ("states", "shots"):
        assert sorted(recorded[section]) == sorted(committed[section]), RERUN
        for game_type, value in committed[section].items():
            assert key_paths(recorded[section][game_type]) == key_paths(value), (
                f"{section}/{game_type}: {RERUN}"
            )
