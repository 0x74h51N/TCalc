#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""probe editor: a text in the app's editor, then key steps, the widget tree and cursor after each."""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
from enum import StrEnum
from typing import assert_never

from PySide6.QtCore import Qt
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QWidget

from probes.app import app_window, save_png, settle
from probes.options import Options, read_inputs
from probes.rows import ExtraCell, Layer, ProbeError, Row, format_rows
from probes.tree import tree_row
from tcalc.core.ops import Operation
from tcalc.ui.window import MainWindow

STEP_SEPARATOR = ":"


class NavKey(StrEnum):
    """Single-key navigation steps pressed through the app's keyboard handler."""

    LEFT = "left"
    RIGHT = "right"
    UP = "up"
    DOWN = "down"
    BS = "bs"


class NamedStepKind(StrEnum):
    """Parameterized step prefixes of the form KIND:ARGUMENT."""

    KEY = "key"
    TEXT = "text"


@dataclass(frozen=True)
class NavStep:
    raw: str
    key: NavKey


@dataclass(frozen=True)
class KeypadStep:
    raw: str
    op: Operation


@dataclass(frozen=True)
class TextStep:
    raw: str
    text: str


type EditorStep = NavStep | KeypadStep | TextStep


_QT_KEYS: dict[NavKey, Qt.Key] = {
    NavKey.LEFT: Qt.Key.Key_Left,
    NavKey.RIGHT: Qt.Key.Key_Right,
    NavKey.UP: Qt.Key.Key_Up,
    NavKey.DOWN: Qt.Key.Key_Down,
    NavKey.BS: Qt.Key.Key_Backspace,
}


def _focused() -> QWidget:
    focus = QApplication.focusWidget()
    if focus is None:
        raise ProbeError("editor window has no focused widget")
    return focus


def parse_step(raw: str) -> EditorStep:
    """Parse and validate one --step argument eagerly before opening the Qt window."""
    if raw in NavKey:
        return NavStep(raw, NavKey(raw))
    prefix, separator, argument = raw.partition(STEP_SEPARATOR)
    if separator and prefix in NamedStepKind:
        kind = NamedStepKind(prefix)
        match kind:
            case NamedStepKind.KEY:
                if argument not in Operation.__members__:
                    raise ProbeError(
                        f"no operation {argument!r}; the names are Operation's, e.g. DIV, POW, ROOT"
                    )
                return KeypadStep(raw, Operation[argument])
            case NamedStepKind.TEXT:
                return TextStep(raw, argument)
            case _:
                assert_never(kind)
    valid = [*(str(k) for k in NavKey), *(f"{k}{STEP_SEPARATOR}..." for k in NamedStepKind)]
    raise ProbeError(f"no step {raw!r}; the steps are {', '.join(valid)}")


def _apply_step(window: MainWindow, step: EditorStep) -> None:
    match step:
        case NavStep(key=key):
            QTest.keyClick(_focused(), _QT_KEYS[key])
        case KeypadStep(op=op):
            window.controller.handle_key(op.symbol, op)
        case TextStep(text=text):
            QTest.keyClicks(_focused(), text)
        case _:
            assert_never(step)


def editor_rows(
    window: MainWindow,
    text: str,
    steps: Sequence[EditorStep],
    beside: tuple[ExtraCell, ...] = (),
) -> list[Row]:
    """The tree after the text is set, then after each step; the input column names the step."""
    editor = window.calc_widget.display.editor
    editor.set_plain_text(text)
    settle()
    rows = [tree_row(text, Layer.EDITOR, editor._root).with_extra(*beside)]
    for step in steps:
        _apply_step(window, step)
        settle()
        rows.append(tree_row(step.raw, Layer.EDITOR, editor._root).with_extra(*beside))
    return rows


def run(options: Options) -> int:
    inputs = read_inputs(options, grouped=False)
    steps = [parse_step(raw) for raw in options.steps]
    with app_window(options.theme) as window:
        rows = [row for one in inputs for row in editor_rows(window, one.text, steps, one.beside)]
        if options.png is not None:
            # the display, so the editor is drawn on its background
            save_png(window.calc_widget.display, options.png)
    print(format_rows(rows), end="")
    return 0
