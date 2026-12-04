#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The probe commands that open the editor or render widgets, on the real app and binding."""

from __future__ import annotations

from pathlib import Path

import calc_native
import pytest
from probes.__main__ import main
from probes.eval_cmd import eval_rows
from probes.rows import Column, Layer, Row, ValueType, parse_rows
from PySide6.QtGui import QImage

from tcalc.ui.widgets.calc.display.expression.expression import Expression

SHOT_WIDTH = 800
SHOT_HEIGHT = 600


def test_eval_rows(expression_widget: Expression) -> None:
    rows = {
        row.layer: row for row in eval_rows(expression_widget, "1/3", calc_native.AngleUnit.RAD)
    }
    assert (rows[Layer.EVAL].type, rows[Layer.EVAL].value) == (ValueType.RATIONAL, "1/3")
    # = writes the decimal, which a typed decimal reads back as BigReal
    assert rows[Layer.ROUND_TRIP].value.startswith(ValueType.BIG_REAL)


def test_eval_rows_error(expression_widget: Expression) -> None:
    rows = {
        row.layer: row for row in eval_rows(expression_widget, "1/0", calc_native.AngleUnit.RAD)
    }
    assert rows[Layer.EVAL].type == "Error"


def _table(capsys: pytest.CaptureFixture[str], argv: list[str]) -> list[Row]:
    assert main(argv) == 0
    return parse_rows(capsys.readouterr().out)


@pytest.mark.usefixtures("isolated_app")
def test_editor_steps(capsys: pytest.CaptureFixture[str], tmp_path: Path) -> None:
    picture = tmp_path / "e.png"
    rows = _table(
        capsys,
        ["editor", "\\frac{1}{2}", "--step", "left", "--step", "text:7", "--png", str(picture)],
    )
    assert [row.input for row in rows] == ["\\frac{1}{2}", "left", "text:7"]
    assert all(row.value.count("|") == 1 for row in rows)
    assert rows[-1].extra_value(Column.PLAIN) == "\\frac{1}{72}"
    assert QImage(str(picture)).width() > 0


@pytest.mark.usefixtures("isolated_app")
def test_render_tree(capsys: pytest.CaptureFixture[str]) -> None:
    rows = _table(capsys, ["render", "\\root{8}{3}"])
    assert rows[-1].layer == Layer.TREE
    assert rows[-1].value == "'' Root<'8' ; '3'> ''"


@pytest.mark.usefixtures("isolated_app")
def test_paint_boxes(capsys: pytest.CaptureFixture[str]) -> None:
    rows = _table(capsys, ["paint", "\\frac{1}{2}"])
    assert [row.type.strip() for row in rows[:2]] == ["Row", "FractionPaint"]
    assert rows[0].value.startswith("0 ")


@pytest.mark.usefixtures("isolated_app")
def test_shot_window(capsys: pytest.CaptureFixture[str], tmp_path: Path) -> None:
    picture = tmp_path / "w.png"
    rows = _table(
        capsys,
        ["shot", "1/3", "--size", f"{SHOT_WIDTH}x{SHOT_HEIGHT}", "--png", str(picture)],
    )
    assert [(row.layer, row.value) for row in rows] == [
        (Layer.EDITOR, "1 ÷ 3"),
        (Layer.DISPLAY, "0.33333333333333333333"),
    ]
    assert QImage(str(picture)).size().toTuple() == (SHOT_WIDTH, SHOT_HEIGHT)
