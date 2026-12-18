#
#
#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
from __future__ import annotations

import logging
from collections.abc import Callable

import calc_native
from calc_native import Calculator

from tcalc.app_state import AngleUnit, get_app_state
from tcalc.core.constants import CONST_NAMES, SUBSCRIPT_CONST_NAMES, strip_subscript
from tcalc.core.ops import Operation
from tcalc.core.utils import CalcValue, fraction_text, is_number_token
from tcalc.errors import CalculatorError, ErrorKind, Msg
from tcalc.ui.config import CONFIG
from tcalc.ui.controller.menubar import EditOperations
from tcalc.ui.props import StatusKind
from tcalc.ui.widgets import History, MemoryBar
from tcalc.ui.widgets.calc.display.display import Display
from tcalc.ui.widgets.calc.topbar.topbar import TopBar
from tcalc.ui.widgets.history.storage import HistoryEntry

from ...core.native_eval import evaluate_branch
from ...core.parser import tokenize
from ..widgets.calc.topbar.defins import MEMORY_KEYS, MemoryKey
from .utils import apply_hyp_variant, format_result

_log = logging.getLogger("tcalc.ui.controller")


def _short_error_for_expression(expression: str, tokens: list[calc_native.Token]) -> str | None:
    """Return a short user-facing error if the expression has bare comma
    outside any Paren/Bracket. Otherwise None (caller uses raw error text)."""
    if "," not in expression:
        return None
    for tok in tokens:
        if tok.kind in (calc_native.TokenKind.Paren, calc_native.TokenKind.Call):
            return None
    return Msg.USE_LIST_OR_POINT


def _compute_status(tokens: list[calc_native.Token]) -> tuple[str, StatusKind | None]:
    """Top-level token analysis -> ('status text', 'info' | 'error' | '').

    Surfaces a friendly hint while the user is typing an unclosed
    Collection literal. Returns ('', None) when no hint applies; the
    caller then falls back to the live error text (if any) or shows
    nothing.
    """
    if len(tokens) != 1:
        return "", None
    tok = tokens[0]
    const_name = None
    if tok.kind == calc_native.TokenKind.Const:
        const_name = CONST_NAMES[tok.as_const().id]
    elif (
        tok.kind == calc_native.TokenKind.Latex
        and tok.as_latex().kind == calc_native.LatexKind.Subscript
    ):
        const_name = SUBSCRIPT_CONST_NAMES.get(strip_subscript(calc_native.token_text(tok)))
    if const_name is not None:
        return f"{const_name} Constant", StatusKind.INFO
    if tok.kind != calc_native.TokenKind.Paren:
        return "", None
    par = tok.as_paren()
    arity = len(par.elements)
    if par.kind == calc_native.ParenKind.Bracket:
        word = {0: "none", 1: "one", 2: "two", 3: "three"}.get(arity, str(arity))
        return f"{word} element list", StatusKind.INFO
    if par.kind == calc_native.ParenKind.Paren:
        if arity < 2:
            return "", None
        word = {2: "two", 3: "three"}.get(arity, str(arity))
        return f"{word} element point", StatusKind.INFO
    return "", None


class CalculatorController:
    """Main controller handling calculator input, expression state and display updates."""

    def __init__(
        self,
        calculator: Calculator,
        display: Display,
        history: History,
        memory_bar: MemoryBar,
        edit_ops: EditOperations,
        topbar: TopBar,
    ) -> None:
        self._calculator: Calculator = calculator
        self._display: Display = display
        self._history: History = history
        self._memory_bar: MemoryBar = memory_bar
        self._edit_ops: EditOperations = edit_ops
        self._topbar: TopBar = topbar
        self._app_state = get_app_state()

        self._display.expression_changed.connect(self._on_expression_input)

        self._expression = self._display.editor.get_plain_text()

        self.tokens: list[calc_native.Token] = []
        self._tokenized: calc_native.TokensBranch
        self._result: CalcValue | None = None
        self._just_solved = False
        self._error_text: str | None = None
        self._error_detail: str | None = None
        self._force_error_display = False

        self._memory_ops = {str(k.operation) for k in MEMORY_KEYS}

        # Build handlers dictionary
        self._handlers: dict[Operation, Callable[[str], None]] = self._build_handlers()
        self._memory_bar.set_memory("")
        self._compute_and_update()

    def handle_key(self, label: str, operation: object) -> None:
        self._just_solved = False

        if operation == "shift":
            self._app_state.shifted = not self._app_state.shifted
            return

        if isinstance(operation, str) and operation in self._memory_ops:
            self._handle_memory(operation)

        elif isinstance(operation, Operation):
            # Hyp variant
            operation = apply_hyp_variant(operation, self._app_state.hyp)
            label = operation.symbol
            handler = self._handlers.get(operation)
            assert handler is not None
            handler(label)
        elif isinstance(operation, calc_native.LatexKind):
            self._display.editor.insert_expr_str(operation)
        else:
            self._handle_digit(label)

    # -- Handlers ---------------------------------------------------------

    def _handle_digit(self, label: str) -> None:
        self._display.editor.apply_key(label, Operation.DIGIT)

    def _handle_equals(self) -> None:
        """Evaluate expression, update history and show result."""
        if not self.tokens:
            return

        if self._result is None:
            self._force_error_display = True
            self._compute_and_update()
            return

        flat_text = calc_native.tokens_to_flat_text(self._tokenized.tokens)
        entry = HistoryEntry(
            self._expression, format_result(self._result, group=True), self._tokenized, flat_text
        )
        self._history.update_history(entry)
        self._just_solved = True
        # The editor re-tokenizes its plain text; the default (ungrouped) form is
        # tokenizer-safe, since the comma is the list/point separator.
        expr_res = format_result(self._result)
        self._display.editor.set_plain_text(expr_res)
        self._expression = expr_res

        self._edit_ops.reset_navigation()

    def _handle_clear(self) -> None:
        self._display.editor.set_plain_text("")
        self._expression = ""
        self._result = None
        self._display.result.clear_result()
        self._edit_ops.reset_navigation()

    def _handle_memory(self, op: str) -> None:
        def recall() -> None:
            if self._app_state.memory is None:
                return
            mem = self._app_state.memory
            if (
                CONFIG.memory.keep_rational
                and isinstance(mem, calc_native.Rational)
                and mem.denominator != 1
            ):
                token = fraction_text(mem)
            else:
                token = format_result(mem)
            self._display.editor.insert_text(token)

        def store(value: CalcValue) -> None:
            self._app_state.memory = value

        def add(value: CalcValue) -> None:
            mem = self._app_state.memory
            if mem is None:
                self._app_state.memory = value
                return
            # A memory sum is one operation with no row behind it, so it goes straight to
            # the operation the evaluator would have reached: adding a BigReal to a
            # Rational is a promotion the bound types cannot make on their own.
            self._app_state.memory = calc_native.apply(
                self._calculator,
                calc_native.OpId.Add,
                [mem, value],
                self._app_state.angle_unit,
            )

        def with_value(fn: Callable[[CalcValue], None]) -> None:
            value = self._result
            if value is None:
                self._force_error_display = True
                self._compute_and_update()
                return
            # Memory is scalar-only; reject collections at the single write path
            # so MR/M+ never operate on a list/point.
            if isinstance(value, calc_native.Collection):
                self._display.result.update_res(
                    self._display.result.result_label.text(),
                    result=value,
                    status_text=Msg.MEMORY_NUMBERS_ONLY,
                    status_kind=StatusKind.ERROR,
                )
                return
            fn(value)

        actions: dict[str, Callable[[], None]] = {
            MemoryKey.MC.value: lambda: setattr(self._app_state, "memory", None),
            MemoryKey.MR.value: recall,
            MemoryKey.MS.value: lambda: with_value(store),
            MemoryKey.M_PLUS.value: lambda: with_value(add),
        }
        action = actions.get(op)
        if action is None:
            return
        action()
        self._topbar.set_memory_available(self._app_state.memory is not None)
        self._memory_bar.set_memory(
            ""
            if self._app_state.memory is None
            else format_result(self._app_state.memory, group=True)
        )

    # Mode handlers
    def _toggle_hyp(self) -> None:
        self._app_state.hyp = not self._app_state.hyp

    def set_angle_unit(self, unit: AngleUnit) -> None:
        self._app_state.angle_unit = unit
        self._compute_and_update()

    # -- Handle factory ------------------------------------------------------

    def _build_handlers(self) -> dict[Operation, Callable[[str], None]]:
        """Auto-generate operation handlers based on Operation attributes"""
        handlers: dict[Operation, Callable[[str], None]] = {}

        # Special handlers
        handlers.update(
            {
                Operation.DIGIT: self._handle_digit,
                Operation.DOT: lambda _: self._handle_digit(Operation.DOT.symbol),
                Operation.COMMA: lambda _: self._handle_digit(Operation.COMMA.symbol),  # pyright: ignore[reportAttributeAccessIssue]
                Operation.EQUALS: lambda _: self._handle_equals(),
                Operation.CLEAR: lambda _: self._handle_clear(),
                Operation.BACKSPACE: lambda _: self._display.editor.backspace(),
                Operation.NEGATE: lambda _: self._display.editor.handle_negate(),
                Operation.HYP: lambda _: self._toggle_hyp(),
                Operation.DIV: lambda _: self._display.editor.insert_expr_str(
                    calc_native.LatexKind.Frac
                ),
                Operation.POW: lambda _: self._display.editor.insert_expr_str(
                    calc_native.LatexKind.Pow
                ),
                Operation.ROOT: lambda _: self._display.editor.insert_expr_str(
                    calc_native.LatexKind.Root
                ),
            }
        )

        def _make_set_operator_handler(operation: Operation) -> Callable[[str], None]:
            def _handler(_label: str) -> None:
                self._display.editor.apply_key(operation.symbol, operation)

            return _handler

        # Auto-generate for operators (binary, postfix, parens)
        for op in Operation:
            if op in handlers:
                continue
            handlers[op] = _make_set_operator_handler(op)

        return handlers

    # -- Helpers ----------------------------------------------------------

    def _evaluate_tokens(
        self, branch: calc_native.TokensBranch, calculator: Calculator, unit: AngleUnit
    ) -> CalcValue | None:
        try:
            return evaluate_branch(branch, calculator, unit)
        except CalculatorError as exc:
            # Drop the embedded detail (kept in the exception for logging);
            # surface only the short ErrorKind.value to the user.
            msg = str(exc)
            self._error_text = msg.split(":", 1)[0] if ":" in msg else msg
            # Math Error / Invalid details explain the reason ("gcd is only
            # defined for integers", "sin takes 1 argument") and surface as a
            # status hint under the short kind. Malformed stays logging-only.
            detail = msg.split(":", 1)[1].strip() if ":" in msg else ""
            surfaced = {ErrorKind.MATH_ERR.value, ErrorKind.INVALID.value}
            self._error_detail = detail if self._error_text in surfaced else None
            _log.debug("Evaluate token error: %s", exc)
            return None
        except Exception as exc:
            # Non-CalculatorError (e.g., pybind11 incompatible-function-args):
            # show a generic short message; full traceback only in debug log.
            self._error_text = "Invalid inputs"
            self._error_detail = None
            _log.debug("Evaluate token native error: %s", exc)
            return None

    def _can_compute_preview(self, tokens: list[calc_native.Token]) -> bool:
        if not tokens:
            return False
        if (
            len(tokens) == 1
            and tokens[0].kind != calc_native.TokenKind.Latex
            and tokens[0].kind != calc_native.TokenKind.Paren
            and tokens[0].kind != calc_native.TokenKind.Call
            and tokens[0].kind != calc_native.TokenKind.Const
        ):
            return is_number_token(tokens[0])

        return True

    def _on_expression_input(self, text: str) -> None:
        # Keyboard typing
        self._expression = text
        self._compute_and_update()
        self._just_solved = False

    def _compute_and_update(self) -> None:
        self._tokenized = tokenize(self._expression)
        self.tokens = self._tokenized.tokens
        _can_preview = self._can_compute_preview(self.tokens)

        status_text, status_kind = _compute_status(self.tokens)

        # Default: keep whatever the result label already shows. Live eval
        # errors (e.g. `[2,` empty element) suppress here, so the user keeps
        # seeing the last good preview while mid-typing instead of flashing.
        # Empty expression clears explicitly.
        result_text = "" if not self.tokens else self._display.result.result_label.text()
        from tcalc.debug import debug_tokens

        _log.debug(debug_tokens(self.tokens))

        if self._force_error_display or _can_preview:
            self._result = self._evaluate_tokens(
                self._tokenized, self._calculator, self._app_state.angle_unit
            )

        if self._result is None:
            if self._force_error_display and self._error_text:
                # Enter pressed — surface error in both status and result.
                short = _short_error_for_expression(self._expression, self.tokens)
                if short is not None:
                    status_text = short
                    result_text = "Invalid inputs"
                else:
                    status_text = self._error_detail or self._error_text
                    result_text = self._error_text
                status_kind = StatusKind.ERROR
            # Live preview: keep info status (or empty); eval error stays in
            # self._error_text but is NOT surfaced until force_display.
        else:
            self._error_text = None
            if _can_preview and not self._just_solved:
                result_text = format_result(self._result, group=True)

        self._force_error_display = False
        self._display.result.update_res(
            result_text,
            result=self._result,
            status_text=status_text,
            status_kind=status_kind,
        )
