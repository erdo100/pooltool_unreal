"""The HTML mockups of the Unreal front end (package A5)"""

from __future__ import annotations

import html
import re
from pathlib import Path

import attrs
import pytest

from pooltool.config import DisplayType, GameplayConfig, GraphicsConfig
from pooltool.game.datatypes import GameType
from pooltool.objects.table.collection import TableName

MOCKUPS = Path(__file__).resolve().parents[2] / "ue" / "mockups"
SCREENS = ["hud", "main_menu", "game_setup", "settings", "viewer"]


def _text(name: str) -> str:
    return (MOCKUPS / f"{name}.html").read_text(encoding="utf-8")


def _visible_names(config: type) -> list[str]:
    """Display names of the settings pooltool shows in its menus"""
    names = []
    for field in attrs.fields(config):
        meta = field.metadata
        if meta["display_type"] != DisplayType.NONE:
            names.append(meta["display_name"])
    return names


@pytest.mark.parametrize("name", [*SCREENS, "index"])
def test_files_are_self_contained(name: str):
    text = _text(name)
    assert text.startswith("<!doctype html>")
    assert not re.search(r"https?://|@import|<link |src=", text)
    assert "<title>" in text


def test_index_links_every_screen():
    text = _text("index")
    for name in SCREENS:
        assert f'href="{name}.html"' in text


@pytest.mark.parametrize("name", SCREENS)
def test_screens_link_each_other(name: str):
    text = _text(name)
    assert 'href="index.html"' in text
    for other in SCREENS:
        if other != name:
            assert f'href="{other}.html"' in text


def test_settings_screens_list_every_visible_setting():
    # The plan's settings row: all of these appear on the two screens
    shown = html.unescape(_text("settings") + _text("game_setup"))
    for config in (GraphicsConfig, GameplayConfig):
        for display_name in _visible_names(config):
            assert display_name in shown, display_name
    assert "Cue Collision" in shown  # hidden in pooltool's menu, sent in new_game
    for game_type in GameType:
        assert game_type.value in shown
    for table in TableName:
        assert table.value in shown


def test_hud_has_every_element():
    text = _text("hud")
    for element in (
        "BALL IN HAND",
        "English",
        "Jack",
        "Power",
        "Inning",
        "Press <kbd>h</kbd> to toggle help",
        'id="log"',
        'id="help"',
    ):
        assert element in text, element


def test_viewer_has_its_controls():
    text = _text("viewer")
    for element in ("Previous", "Next", "Parallel", 'id="title"', "Shots"):
        assert element in text, element


@pytest.mark.parametrize("name", SCREENS)
def test_no_red_green_pairing(name: str):
    """No colour that is plainly red or green is used in the pages' styles"""
    text = _text(name)
    for token in re.findall(r"#[0-9a-fA-F]{6}\b", text):
        r, g, b = (int(token[i : i + 2], 16) for i in (1, 3, 5))
        plainly_red = r > 150 and g < 90 and b < 90
        plainly_green = g > 150 and r < 90 and b < 120
        assert not (plainly_red or plainly_green), token
