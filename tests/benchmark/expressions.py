#
#
#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#

"""Shared expression data and factory functions for benchmark & flamegraph tests."""

from __future__ import annotations

import calc_native
import shiboken6
from PySide6.QtCore import QEventLoop
from PySide6.QtWidgets import QVBoxLayout, QWidget

from tcalc.app_state import RenderMode, get_app_state
from tcalc.core.native_eval import evaluate_branch
from tcalc.core.parser import tokenize, tokenize_string
from tcalc.ui.styles import apply_theme
from tcalc.ui.widgets.calc.display.expression.expression import Expression
from tcalc.ui.widgets.history.history import History
from tcalc.ui.widgets.math.painter.math_painter import MathPainter, PaintCanvas
from tcalc.ui.widgets.math.renderer.expression_node import ExpressionSlot, InputKind
from tcalc.ui.widgets.math.renderer.math_render import MathRender
from tcalc.ui.widgets.utils import InputAlign

_DRAIN_MAX_MS = 1000


def drain_events(qapp) -> None:
    qapp.processEvents(QEventLoop.ProcessEventsFlag.AllEvents, _DRAIN_MAX_MS)


# //// Calc pipeline expressions \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

PIPELINE_EXPRESSIONS = {
    "simple": "2 + 3",
    "medium": "2 + 3 * 4 - 5",
    "complex": "sin(45) + cos(30) * tan(60)",
    "heavy": (
        "((1+2)*(3+4))/((5-6)/(7*1e16!))"
        "+ sqrt(16) * log(100)"
        "- floor(3.7) + ceil(2.3)"
        "+ sin(30)^2 + cos(30)^2"
        "- sqrt(144!) * (7 + 8) / (9 - 1)"
    ),
    "sick": (
        "sin(cos(tan(45))) + sqrt(16)*1e16!"
        "* (2^3^2) / (1 + 2 * 3 - 4 / 5)"
        "+ floor(ceil(3.14159)) * log(exp(2))"
        "+ sin(30)^2 + cos(30)^2"
        "- sqrt(144!) * (7 + 8) / (9 - 1)"
        "- ((1+2)*(3+4))/((5-6)/(7*1e16!))"
        "+ sqrt(16) * log(100)"
    ),
}

PIPELINE_THRESHOLDS_MS = {"simple": 1, "medium": 2, "complex": 5, "heavy": 10, "sick": 50}

# //// Iterated-op expressions (sum: closed Faulhaber vs forced brute) \\\\\\\\\\\\\\\\
# Same polynomial body, but the two paths run at DIFFERENT ranges: closed is O(1) in range
# (flat ~us at any range), so it runs at 1M to show production scale; brute is O(range) and
# would take ~15-90s/round at 1M, so it runs at a small, benchmarkable range. Degree drives
# the closed cost (Faulhaber), range drives the brute cost.
_ITERATED_BODIES = {
    "simple": "n",
    "medium": "n^{2}",
    "complex": "(2n+1)^{3}",
    "heavy": "(n+1)^{4}(n-1)^{4}",
    "sick": "(n+1)^{10}(n-1)^{10}",
}
_ITERATED_CLOSED_RANGE = 1_000_000
# The first integer a double cannot hold.
_PAST_EXACT_INT = 2**53 + 1
_ITERATED_BRUTE_RANGE = 20_000
ITERATED_SUM_CLOSED_EXPRESSIONS = {
    tier: f"\\sum_{{n=1}}^{{{_ITERATED_CLOSED_RANGE}}} {body}"
    for tier, body in _ITERATED_BODIES.items()
}
ITERATED_SUM_BRUTE_EXPRESSIONS = {
    tier: f"\\sum_{{n=1}}^{{{_ITERATED_BRUTE_RANGE}}} {body}"
    for tier, body in _ITERATED_BODIES.items()
}


# //// Literal reading in a brute loop \\\\\\\\\\\\\\\\\\
# The brute loop reads its literals again every step. The tiers follow the brute bodies above
# with their integers turned into decimal literals, more of them and on dearer paths of the
# reader at each tier: a short decimal, a longer one, a dot with an exponent, and one past a
# double's digits. sick is the worst body squared.
_LITERAL_BODIES = {
    "simple": "0.5n",
    "medium": "(0.5n^{2}+1.5n)",
    "complex": "((2.5n+1.5)^{3}+0.25n)",
    "heavy": "(3.14159n+1.5e-5)^{4}(2.71828n-2.5e3)^{4}",
    "sick": "((3.14159n+1.5e-5)^{4}(2.71828n-0.1234567890123456789012)^{4})^{2}",
}
ITERATED_LITERAL_EXPRESSIONS = {
    tier: f"\\sum_{{n=1}}^{{{_ITERATED_BRUTE_RANGE}}} {body}"
    for tier, body in _LITERAL_BODIES.items()
}


ITERATED_CLOSED_THRESHOLDS_MS = {
    "simple": 1,
    "medium": 2,
    "complex": 3,
    "heavy": 5,
    "sick": 10,
}

ITERATED_BRUTE_ROUNDS = {
    "simple": (60, 5),
    "medium": (40, 5),
    "complex": (20, 3),
    "heavy": (10, 2),
    "sick": (10, 2),
}

# //// Paren / LaTeX expressions \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

PAREN_EXPRESSIONS = {
    "paren_simple": "(2 + 3) * 4",
    "paren_medium": "((1+2)*(3+4)) / ((5-6)+(7*8))",
    "paren_complex": "[(34+5)*(4*{3+5})+4] - [{2+1}*(7-3)]",
    "paren_heavy": (
        "[(34+5)*(4*{\\frac{4}{3*5}})+4]"
        " + ((1+2)*(3+4))/((5-6)/(7*8))"
        " - [\\frac{100}{\\root{25}} + {3*\\frac{7}{2}}]"
        " + sin(cos(45)) * (2^3)"
    ),
    "paren_sick": (
        "[(34+5)*(4*{\\frac{4}{{3*5}}})+4]"
        " + {\\frac{\\frac{1}{2}}{\\frac{3}{4}}}"
        " * [((1+2)*(3+4))/((5-6)/(7*8))]"
        " - \\root{\\frac{144}{\\frac{12}{1}}}"
        " + [{\\frac{sin(30)}{cos(60)}} * (tan(45) + 1)]"
        " / ((2^{3^2}) - {\\frac{100}{\\root{25}}})"
        " - \\root{\\frac{144}{\\frac{12}{1}}}"
        " + [{\\frac{sin(30)}{cos(60)}} * (tan(45) + 1)]"
        " / ((2^{3^2}) - {\\frac{100}{\\root{25}}})"
    ),
}

# //// Expression render expressions \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

RENDER_EXPRESSIONS = {
    "simple": "\\frac{1}{2}",
    "medium": "\\frac{\\frac{1}{2}}{\\frac{2}{3}}",
    "complex": "\\frac{\\frac{\\frac{1}{2}}{\\frac{2}{3}}}{\\frac{5}{6}}",
    "heavy": (
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})"
        "}"
        "{(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})}"
        "}"
        "{(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})}"
        "}"
        "{(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})}"
        "}"
        "{(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})}"
        "}"
        "{(1+\\frac{2}{3+(\\frac{4}{5}+6)})*(7-\\frac{8}{9+10})}"
    ),
    "sick": (
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{"
        "\\frac{1^{\\frac{2}{3^{\\frac{4}{5^{6}}}}}}"
        "{7^{\\frac{8}{9^{\\frac{10}{11}}}}}"
        "}"
        "{"
        "\\frac{2^{\\frac{3}{4^{\\frac{5}{6^{7}}}}}}"
        "{8^{\\frac{9}{10^{\\frac{11}{12}}}}}"
        "}"
        "}"
        "{"
        "\\frac{3^{\\frac{4}{5^{\\frac{6}{7^{8}}}}}}"
        "{9^{\\frac{10}{11^{\\frac{12}{13}}}}}"
        "}"
        "}"
        "{"
        "\\frac{4^{\\frac{5}{6^{\\frac{7}{8^{9}}}}}}"
        "{10^{\\frac{11}{12^{\\frac{13}{14}}}}}"
        "}"
        "}"
        "{"
        "\\frac{5^{\\frac{6}{7^{\\frac{8}{9^{10}}}}}}"
        "{11^{\\frac{12}{13^{\\frac{14}{15}}}}}"
        "}"
        "}"
        "{"
        "\\frac{6^{\\frac{7}{8^{\\frac{9}{10^{11}}}}}}"
        "{12^{\\frac{13}{14^{\\frac{15}{16}}}}}"
        "}"
        "}"
        "{"
        "\\frac{7^{\\frac{8}{9^{\\frac{10}{11^{12}}}}}}"
        "{13^{\\frac{14}{15^{\\frac{16}{17}}}}}"
        "}"
        "}"
    ),
}

RENDER_THRESHOLDS_MS = {"simple": 10, "medium": 20, "complex": 50, "heavy": 150, "sick": 250}
HISTORY_FIRST_PAINT_THRESHOLDS_MS = {"render_exprs": 30, "50_items": 85, "150_items": 85}

# //// Normalize expressions \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

EXPR_NO_ALIAS = {
    "simple": "2 + 3",
    "medium": "2 + 3 * 4 - 5 * 6",
    "complex": "sin(45) + cos(30) * tan(60)",
    "heavy": "(1 + 2) * (3 - 4) + (5 + 6) - (7 * 8) + (9 - 10)",
    "sick": (
        "(1 + 2) * (3 - 4) + (5 + 6) - (7 * 8) + (9 - 10)"
        " * sin(45) + cos(30) - tan(60) * log(100)"
        " + exp(2) - (2 × 3) * 4 + sin(cos(tan(15)))"
    ),
}

EXPR_WITH_ALIAS = {
    "simple": "2 add 3",
    "medium": "2 add 3 mul 4 sub 5 mul 6",
    "complex": "sin(45) add cos(30) mul tan(60)",
    "heavy": "(1 add 2) mul (3 sub 4) add (5 add 6) sub (7 mul 8) add (9 sub 10)",
    "sick": (
        "(1 add 2) mul (3 sub 4) add (5 add 6) sub (7 mul 8) add (9 sub 10)"
        " mul sin(45) add cos(30) sub tan(60) mul log(100)"
        " add exp(2) sub (2 mul 3) mul 4 add sin(cos(tan(15)))"
    ),
}

NORMALIZE_THRESHOLDS_MS = {"simple": 15, "medium": 20, "complex": 25, "heavy": 30, "sick": 40}

# //// UI integration thresholds \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

SINGLE_EDIT_THRESHOLDS_MS = {
    "simple": 5,
    "medium": 5,
    "complex": 10,
    "heavy": 15,
    "sick": 25,
}

MULTI_EDIT_THRESHOLDS_MS = {
    "simple": 5,
    "medium": 10,
    "complex": 20,
    "heavy": 50,
    "sick": 100,
}


# //// Factory functions \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\


def make_pipeline_func(expr: str):
    calc = calc_native.Calculator()
    unit = calc_native.AngleUnit.RAD

    def evaluate():
        branch = tokenize(expr)
        return evaluate_branch(branch, calc, unit)

    return evaluate


def make_eval_func(expr: str):
    branch = tokenize(expr)
    calc = calc_native.Calculator()
    unit = calc_native.AngleUnit.RAD
    return lambda: evaluate_branch(branch, calc, unit)


def make_tokenize_func(expr: str):
    return lambda: tokenize_string(expr)


def make_shunting_func(expr: str):
    tokens = tokenize_string(expr)
    return lambda: calc_native.shunting_yard(tokens)


def make_editor_func(qapp, expr: str):
    def render():
        widget = Expression()
        widget.set_plain_text(expr)
        widget.show()
        drain_events(qapp)
        widget.close()
        shiboken6.delete(widget)

    return render


def make_painter_func(qapp, expr: str):
    tokenized = tokenize(expr)
    mp = MathPainter()

    def paint():
        canvas = PaintCanvas()
        font = canvas.font()
        tree = mp.paint_tree(tokenized, font)
        canvas.set_tree(tree, font)
        canvas.show()
        drain_events(qapp)
        canvas.close()
        shiboken6.delete(canvas)

    return paint


def make_render_func(qapp, expr: str):
    tokenized = tokenize(expr)

    def render():
        host = QWidget()
        layout = QVBoxLayout(host)
        layout.setContentsMargins(0, 0, 0, 0)
        slot = ExpressionSlot(
            kind=InputKind.MAIN,
            key=InputKind.MAIN.value,
            align=InputAlign.RIGHTT,
        )
        layout.addWidget(slot)
        seg = slot.default_input()

        renderer = MathRender(read_only=True)
        renderer.render_node(seg, tokenized)

        host.show()
        drain_events(qapp)
        host.close()
        shiboken6.delete(host)

    return render


def make_normalize_func(qapp, expr: str):
    def normalize():
        widget = Expression()
        widget.set_plain_text(expr)
        widget.show()
        drain_events(qapp)
        widget.close()
        shiboken6.delete(widget)

    return normalize


def setup_widget(qapp, expr: str) -> Expression:
    widget = Expression()
    widget.set_plain_text(expr)
    widget.show()
    drain_events(qapp)
    return widget


def make_incremental_edit_func(qapp, widget: Expression):
    edits = widget.expression_inputs()
    step = [0]

    def edit_step():
        if not edits:
            return
        target = edits[step[0] % len(edits)]
        text = target.text()

        if text.endswith("1") and len(text) > 1:
            target.setText(text[:-1])
        else:
            target.setText(text + "1")
        drain_events(qapp)

    return edit_step


def make_history_init_func(qapp, math_mode: bool = False, first_paint_only: bool = False):
    app_state = get_app_state()

    def init_history():
        prev_mode = app_state._history_mode
        if math_mode:
            app_state._history_mode = RenderMode.MATH
        try:
            h = History()
            h.show()
            if first_paint_only:
                qapp.sendPostedEvents()
            else:
                drain_events(qapp)
            shiboken6.delete(h)
        finally:
            if math_mode:
                app_state._history_mode = prev_mode

    return init_history


def make_multi_edit_func(qapp, widget: Expression, num_steps: int = 5):
    edits = widget.expression_inputs()

    def multi_edit():
        if not edits:
            return
        for i in range(min(num_steps, len(edits))):
            target = edits[i]
            text = target.text()
            if text.endswith("1") and len(text) > 1:
                target.setText(text[:-1])
            else:
                target.setText(text + "1")
        drain_events(qapp)

    return multi_edit


# //// Collection benchmark datasets \\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\\

COLLECTION_SCALAR_SIZES = {
    "simple": 10,
    "medium": 100,
    "complex": 1_000,
    "heavy": 10_000,
    "sick": 25_000,
}

# Aggregation stresses build+reduce at 10x the scalar counts, sick pinned to 1M elements.
COLLECTION_AGG_SIZES = {tier: n * 10 for tier, n in COLLECTION_SCALAR_SIZES.items()}
COLLECTION_AGG_SIZES["sick"] = 1_000_000

COLLECTION_CALC_SIZES = {
    "simple": 5,
    "medium": 50,
    "complex": 200,
    "heavy": 500,
    "sick": 1_000,
}

# (rounds, warmup_rounds) per tier for the slow tokenize/e2e string benchmarks.
# Aggregation reductions are cheap and use run_benchmark defaults instead.
COLLECTION_ROUNDS = {
    "simple": (120, 10),
    "medium": (120, 10),
    "complex": (120, 10),
    "heavy": (10, 2),
    "sick": (10, 2),
}

# Per-tier thresholds (ms), sized for the CI runner (the gating environment), not the
# dev machine. CI is uniformly slower per group — tokenize (native, clock-bound) ~2.5x,
# e2e (Python-bound) ~1.45x — and every tier scales linearly, so these are ~1.35x over
# the observed CI medians (noise margin), catching gross regressions without flaking.
# Scalar tiers carry ~25x more elements than calc, so they get their own (higher) map.
COLLECTION_TOKENIZE_CALC_THRESHOLDS_MS = {
    "simple": 0.15,
    "medium": 0.7,
    "complex": 3,
    "heavy": 10,
    "sick": 25,
}
COLLECTION_TOKENIZE_SCALAR_THRESHOLDS_MS = {
    "simple": 0.15,
    "medium": 0.7,
    "complex": 5.6,
    "heavy": 100,
    "sick": 200,
}
COLLECTION_E2E_CALC_THRESHOLDS_MS = {
    "simple": 2,
    "medium": 17,
    "complex": 70,
    "heavy": 250,
    "sick": 500,
}
COLLECTION_E2E_SCALAR_THRESHOLDS_MS = {
    "simple": 1,
    "medium": 5,
    "complex": 50,
    "heavy": 500,
    "sick": 1300,
}


def make_scalar_collection_expr(n: int) -> str:
    """List of n decimal scalars: '[0.5,1.5,...]' (decimals -> double arm)."""
    return "[" + ",".join(f"{i + 0.5}" for i in range(n)) + "]"


def make_int_collection_expr(n: int) -> str:
    """List of n integers: '[0,1,...]' (integers -> Int64 arm)."""
    return "[" + ",".join(str(i) for i in range(n)) + "]"


def make_with_zero_collection_expr(n: int) -> str:
    """List of n decimals starting at 0.0: '[0.0,1.5,...]' (min is 0, double arm)."""
    return "[0.0" + "".join(f",{i + 0.5}" for i in range(1, n)) + "]"


def make_constant_collection_expr(n: int) -> str:
    """List of n equal decimals: '[1.5,1.5,...]' (var is 0, double arm)."""
    return "[" + ",".join(["1.5"] * n) + "]"


def make_past_2_53_collection_expr(n: int) -> str:
    """List of n integers from 2^53 + 1: Int64 items a double cannot hold."""
    return "[" + ",".join(str(_PAST_EXACT_INT + i) for i in range(n)) + "]"


def make_zero_mean_collection_expr(n: int) -> str:
    """List of n decimals in +-(i+0.5) pairs, whose sum is exactly 0 (double arm)."""
    return "[" + ",".join(f"{(-1) ** i * (i // 2 + 0.5)}" for i in range(n)) + "]"


def make_calc_collection_expr(n: int) -> str:
    """List of n single-op elements with decimal operands: '[0+1.5,1+2.5,...]'."""
    return "[" + ",".join(f"{i}+{i + 1.5}" for i in range(n)) + "]"


def make_theme_switch_func(qapp, window: QWidget):
    variants = ["light", "dark"]
    step = [0]

    def switch_theme():
        apply_theme(qapp, variants[step[0] % 2])
        step[0] += 1
        drain_events(qapp)
        window.repaint()

    return switch_theme
