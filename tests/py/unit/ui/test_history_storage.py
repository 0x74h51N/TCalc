#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
from __future__ import annotations

import pickle
from dataclasses import dataclass
from types import SimpleNamespace

import pytest


@dataclass(frozen=True)
class FakeEntry:
    expression: str


@pytest.fixture
def history_file(tmp_path, monkeypatch):
    path = tmp_path / "history.dat"
    monkeypatch.setattr("tcalc.ui.widgets.history.storage._history_path", lambda: path)
    return path


def test_load_history_reads_the_saved_list(history_file):
    from tcalc.ui.widgets.history.storage import load_history

    entries = [FakeEntry("1+2"), FakeEntry("3")]
    history_file.write_bytes(pickle.dumps(entries))

    assert load_history() == entries


def test_load_history_without_a_file_is_empty(history_file):
    from tcalc.ui.widgets.history.storage import load_history

    assert load_history() == []


def test_load_history_of_an_unreadable_file_is_empty(history_file):
    from tcalc.ui.widgets.history.storage import load_history

    history_file.write_bytes(b"not a pickle")

    assert load_history() == []


def test_save_history_keeps_the_last_max_items(history_file, monkeypatch):
    from tcalc.ui.widgets.history.storage import save_history

    monkeypatch.setattr(
        "tcalc.ui.widgets.history.storage.CONFIG",
        SimpleNamespace(history=SimpleNamespace(max_items=2)),
    )

    save_history([FakeEntry("a"), FakeEntry("b"), FakeEntry("c")])

    assert pickle.loads(history_file.read_bytes()) == [FakeEntry("b"), FakeEntry("c")]
