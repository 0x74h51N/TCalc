#
#
#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#

from __future__ import annotations

from typing import ClassVar

from PySide6.QtGui import QPainter, QPainterPath, QPaintEvent, QPen, QTransform
from PySide6.QtWidgets import QSizePolicy, QWidget

from tcalc.theme import get_theme

SQRT_WIDTH = 25
SQRT_LEFT_RATIO = 0.35
ROUND_PAREN_WIDTH = 8
SQUARE_BRACKET_WIDTH = 8
CURLY_BRACE_WIDTH = 12
PEN_WIDTH = 2

# The Σ and Π glyph box (human agent), fixed whatever the body or the bounds hold.
ITERATED_GLYPH_W = 26
ITERATED_GLYPH_H = 36
# Σ's box: its bars reach past the shared box to the right, its diagonals keep that box's shape (human agent).
SIGMA_GLYPH_W = 30
# The row font height (px) that box is drawn for, the default window's; the editor scales the box
# by the row's font, so it follows the window (human agent).
ITERATED_GLYPH_FONT_H = 26
# Vertical gap between the glyph and each bound.
ITERATED_BOUND_GAP = 1
# Σ: where the diagonals meet, as a share of the width, and the end ticks, as a share of the height.
SIGMA_WAIST = 0.55
SIGMA_TICK = 0.15
# Π: how far each leg stands in from the bar's end, as a share of the width.
PI_LEG_INSET = 0.2


# Horizontal gap between a base and its script. Shared by the paint and widget
# renderers so both sit the same. The vertical offset is not a constant see SCRIPT_DROP.
SCRIPT_GAP_X = 1

# Font scale per script level, TeX-style: text, script, scriptscript. The last
# entry is the floor, deeper scripts stay there instead of vanishing.
SCRIPT_SCALES = (1.0, 0.7, 0.45)

# A script's inner edge hangs off the base by half the base glyph. A box base
# (paren, fraction) has no glyph height to halve, and halving the box instead
# would sink the script toward its middle, so estimate the glyph back from the
# script's own: the script is SCRIPT_SCALES[1] of its base, hence half a base
# glyph is this fraction of the script's glyph.
SCRIPT_DROP = 0.5 / SCRIPT_SCALES[1]


def script_level(level: int) -> int:
    """The level a script rides at, one step down from its base and floored."""
    return min(level + 1, len(SCRIPT_SCALES) - 1)


def sqrt_path(w: float, h: float) -> QPainterPath:
    path = QPainterPath()
    path.moveTo(0, h * SQRT_LEFT_RATIO)
    path.lineTo(w * 0.25, h * SQRT_LEFT_RATIO)
    path.lineTo(w * 0.45, h)
    path.lineTo(w, 0)
    return path


def sigma_path(w: float, h: float) -> QPainterPath:
    m = PEN_WIDTH / 2
    path = QPainterPath()
    path.moveTo(w - m, m + h * SIGMA_TICK)
    path.lineTo(w - m, m)
    path.lineTo(m, m)
    # The diagonals are drawn in the shared box's width, so only the bars grow
    path.lineTo(w * ITERATED_GLYPH_W / SIGMA_GLYPH_W * SIGMA_WAIST, h / 2)
    path.lineTo(m, h - m)
    path.lineTo(w - m, h - m)
    path.lineTo(w - m, h - m - h * SIGMA_TICK)
    return path


def pi_path(w: float, h: float) -> QPainterPath:
    m = PEN_WIDTH / 2
    left = w * PI_LEG_INSET
    right = w - left
    path = QPainterPath()
    path.moveTo(m, m)
    path.lineTo(w - m, m)
    path.moveTo(left, m)
    path.lineTo(left, h - m)
    path.moveTo(right, m)
    path.lineTo(right, h - m)
    return path


def _mirror(path: QPainterPath, w: float) -> QPainterPath:
    return QTransform(-1, 0, 0, 1, w, 0).map(path)


def curly_brace_path(w: float, h: float, opening: bool) -> QPainterPath:
    mid_y = h / 2
    r = min(w * 0.8, h * 0.15)
    path = QPainterPath()
    path.moveTo(w, 0)
    path.quadTo(w * 0.3, 0, w * 0.3, r)
    path.lineTo(w * 0.3, mid_y - r)
    path.quadTo(w * 0.3, mid_y, 0, mid_y)
    path.quadTo(w * 0.3, mid_y, w * 0.3, mid_y + r)
    path.lineTo(w * 0.3, h - r)
    path.quadTo(w * 0.3, h, w, h)
    return path if opening else _mirror(path, w)


def round_paren_path(w: float, h: float, opening: bool) -> QPainterPath:
    p = PEN_WIDTH
    path = QPainterPath()
    path.moveTo(w, 0)
    path.quadTo(p, h * 0.25, p, h * 0.5)
    path.quadTo(p, h * 0.75, w, h)
    return path if opening else _mirror(path, w)


def square_bracket_path(w: float, h: float, opening: bool) -> QPainterPath:
    path = QPainterPath()
    path.moveTo(w, 0)
    path.lineTo(w * 0.3, 0)
    path.lineTo(w * 0.3, h)
    path.lineTo(w, h)
    return path if opening else _mirror(path, w)


class MathPrimitive(QWidget):
    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self._pen_width = 2.0

    def setPenWidth(self, width: float) -> None:
        self._pen_width = width
        self.update()

    def build_path(self, w: float, h: float) -> QPainterPath:
        raise NotImplementedError

    def paintEvent(self, event: QPaintEvent) -> None:
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        theme = get_theme()
        pen = QPen(theme.qcolor(theme.look.display.radical_symbol_color))
        pen.setWidthF(self._pen_width)
        painter.setPen(pen)
        path = self.build_path(float(self.width()), float(self.height()))
        painter.drawPath(path)


class SqrtSymbol(MathPrimitive):
    WIDTH = SQRT_WIDTH

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__()
        self.setMinimumWidth(self.WIDTH)
        self._pen_width = 2.0

    def build_path(self, w: float, h: float) -> QPainterPath:
        return sqrt_path(w, h)


class ParenGlyph(MathPrimitive):
    WIDTH = 10

    def __init__(self, parent: QWidget | None, opening: bool) -> None:
        super().__init__(parent)
        self._opening = opening
        self._pen_width = PEN_WIDTH
        self.setFixedWidth(self.WIDTH)
        self.setSizePolicy(QSizePolicy.Policy.Fixed, QSizePolicy.Policy.Expanding)

    def _build(self, w: float, h: float) -> QPainterPath:
        raise NotImplementedError

    def build_path(self, w: float, h: float) -> QPainterPath:
        path = self._build(w, h)
        if not self._opening:
            path = _mirror(path, w)
        return path


class CurlyBrace(ParenGlyph):
    WIDTH = CURLY_BRACE_WIDTH

    def _build(self, w: float, h: float) -> QPainterPath:
        return curly_brace_path(w, h, True)


class RoundParen(ParenGlyph):
    WIDTH = ROUND_PAREN_WIDTH

    def _build(self, w: float, h: float) -> QPainterPath:
        return round_paren_path(w, h, True)


class SquareBracket(ParenGlyph):
    WIDTH = SQUARE_BRACKET_WIDTH

    def _build(self, w: float, h: float) -> QPainterPath:
        return square_bracket_path(w, h, True)


class IteratedSymbol(MathPrimitive):
    GLYPH_W: ClassVar[int]

    def __init__(self, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self._pen_width = PEN_WIDTH
        self.setFixedSize(self.GLYPH_W, ITERATED_GLYPH_H)


class SumSymbol(IteratedSymbol):
    GLYPH_W = SIGMA_GLYPH_W

    def build_path(self, w: float, h: float) -> QPainterPath:
        return sigma_path(w, h)


class ProdSymbol(IteratedSymbol):
    GLYPH_W = ITERATED_GLYPH_W

    def build_path(self, w: float, h: float) -> QPainterPath:
        return pi_path(w, h)
