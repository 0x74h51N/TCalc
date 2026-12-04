#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""probe shot: the app's whole window with a text typed in, at a size and a theme, as a PNG."""

from __future__ import annotations

from PySide6.QtCore import QSize

from probes.app import app_window, save_png, settle
from probes.options import Options, read_inputs
from probes.rows import ExtraCell, Layer, ProbeError, Row, format_rows, text_row
from tcalc.ui.window import MainWindow


def window_rows(window: MainWindow, text: str, beside: tuple[ExtraCell, ...] = ()) -> list[Row]:
    """The text in the editor, and what the editor and the result line then show."""
    display = window.calc_widget.display
    display.editor.set_plain_text(text)
    settle()
    return [
        text_row(text, Layer.EDITOR, display.editor.get_plain_text()).with_extra(*beside),
        text_row(text, Layer.DISPLAY, display.result.result_label.text()).with_extra(*beside),
    ]


def run(options: Options) -> int:
    if options.png is None:
        raise ProbeError("shot needs --png FILE")
    inputs = read_inputs(options)
    size = QSize(options.size.width, options.size.height) if options.size is not None else None
    rows: list[Row] = []
    # a window per text, so no result line carries over from the text before
    for index, one in enumerate(inputs):
        with app_window(options.theme) as window:
            if size is not None:
                window.resize(size)
            rows += window_rows(window, one.text, one.beside)
            if index == len(inputs) - 1:
                save_png(window, options.png)
    print(format_rows(rows), end="")
    return 0
