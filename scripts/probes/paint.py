#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""probe paint: the painter's boxes for a text, as a history item paints it in math mode."""

from __future__ import annotations

from PySide6.QtGui import QFont
from PySide6.QtWidgets import QApplication

from probes.app import save_png, settle, styled_app
from probes.options import Options, read_inputs
from probes.rows import Layer, ProbeError, Row, format_rows
from tcalc.core.parser import tokenize
from tcalc.theme import get_theme
from tcalc.ui.widgets.math.painter.layout import LayoutBox, PaintNode, TextLeaf
from tcalc.ui.widgets.math.painter.layout import Row as BoxRow
from tcalc.ui.widgets.math.painter.math_painter import MathPainter, PaintCanvas

INDENT = "  "


def _children(box: LayoutBox) -> list[LayoutBox]:
    match box:
        case BoxRow():
            return list(box.children)
        case PaintNode():
            return [box.left, *([box.right] if box.right is not None else [])]
        case TextLeaf():
            return []
        case _:
            raise ProbeError(f"no children known for a {type(box).__name__}")


def _geometry(box: LayoutBox) -> str:
    numbers = " ".join(f"{n:g}" for n in (box.x, box.y, box.w, box.h, box.above, box.below))
    return f"{numbers} {box.text!r}" if isinstance(box, TextLeaf) else numbers


def _box_rows(text: str, box: LayoutBox, depth: int) -> list[Row]:
    """The box, then its children depth first; the type column is the class, indented by depth."""
    row = Row(text, Layer.PAINT, INDENT * depth + type(box).__name__, _geometry(box))
    return [row, *(r for child in _children(box) for r in _box_rows(text, child, depth + 1))]


def history_font() -> QFont:
    """The font a history item paints its math in (HistoryItem._math_paint)."""
    font = QFont(QApplication.font())
    font.setPointSize(get_theme().look.history.math_font_size)
    return font


def paint_canvas(text: str) -> tuple[PaintCanvas, list[Row]]:
    """The text's box tree placed on a canvas, as set_tree places it, and a row per box."""
    font = history_font()
    tree = MathPainter().paint_tree(tokenize(text), font)
    canvas = PaintCanvas()
    # set_tree places the boxes at once; only a picture needs the canvas shown
    canvas.set_tree(tree, font)
    return canvas, _box_rows(text, tree, 0)


def run(options: Options) -> int:
    inputs = read_inputs(options, grouped=False)
    rows: list[Row] = []
    with styled_app(options.theme):
        last_canvas: PaintCanvas | None = None
        for one in inputs:
            canvas, box_rows = paint_canvas(one.text)
            last_canvas = canvas
            rows.extend(row.with_extra(*one.beside) for row in box_rows)
        if options.png is not None and last_canvas is not None:
            last_canvas.show()
            settle()
            try:
                save_png(last_canvas, options.png)
            finally:
                last_canvas.close()
                settle()
    print(format_rows(rows), end="")
    return 0
