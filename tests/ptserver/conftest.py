"""Fixtures shared by every ptserver test (owner: the integrator)"""

from __future__ import annotations

from collections.abc import Iterator
from pathlib import Path

import pytest

SESSION_DIR_ENV = "POOLTOOL_SESSION_DIR"
"""Same as ``ptserver.session.SESSION_DIR_ENV``; not imported, so that collecting the
tests imports neither pooltool nor numpy."""


@pytest.fixture(scope="session", autouse=True)
def session_dir_for_the_tests(
    tmp_path_factory: pytest.TempPathFactory,
) -> Iterator[Path]:
    """Games the tests play are saved in a temporary folder

    Without this, every test that starts a game server (in this process or as
    ``python -m ptserver``, which inherits the environment) would save its sessions in
    the user's ``%LOCALAPPDATA%\\pooltool_unreal\\sessions``. Tests that need a folder of
    their own (``test_session.py``) set the variable again per test.
    """
    folder = tmp_path_factory.mktemp("sessions")
    with pytest.MonkeyPatch.context() as patch:
        patch.setenv(SESSION_DIR_ENV, str(folder))
        yield folder
