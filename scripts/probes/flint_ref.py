#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Standalone python-flint expression evaluation, formatting, and value parsing.

Evaluates raw Python/python-flint expressions at an explicit working precision
(`with ctx.workdps(digits):`) without Python's built-in `eval()` and without
rewriting numeric literals: write `fmpq(1, 3)` for exact rationals and
`arb("0.1")` for exact decimals.

Available names in expressions:
  Types/modules : acb, arb, fmpq, fmpz, Fraction, Decimal, math
  Constants     : pi, e, tau, phi, i
  Angle trig    : sin, cos, tan, asin, acos, atan, polar  (obey --unit)
  Math helpers  : sinh, cosh, tanh, asinh, acosh, atanh,
                  exp, ln, log10, sqrt, cbrt, gamma
"""

from __future__ import annotations

import ast
import math
import operator
from collections.abc import Callable, Mapping
from decimal import Decimal
from enum import StrEnum
from fractions import Fraction

import calc_native
from flint import acb, arb, ctx, fmpq, fmpz

from probes.rows import DEFAULT_DIGITS as DEFAULT_DIGITS
from probes.rows import ProbeError
from tcalc.core.constants import I_UNIT_CHARS

DEG_HALF_TURN = 180
GRAD_HALF_TURN = 200
_NON_FINITE_TOKENS = frozenset({"inf", "infinity", "nan"})
_BALL_MARKERS = ("[", "]", "+/-")

type Ref = fmpq | acb


class GradeStatus(StrEnum):
    """Closed set of status outcomes emitted by probe grade and probe ref."""

    NOT_GRADED = "not graded"
    NO_SINGLE_DOUBLE = "no single double"
    NOT_FINITE = "not finite"
    REFERENCE_TOO_WIDE = "reference too wide, raise --digits"
    EXACT = "exact"


def ball_of(value: Ref | arb) -> acb:
    return value if isinstance(value, acb) else acb(value)


def is_non_finite_token(text: str) -> bool:
    """Whether text is an optional single sign followed by inf, infinity, or nan."""
    stripped = text.strip()
    body = stripped[1:] if stripped[:1] in "+-" else stripped
    return body.lower() in _NON_FINITE_TOKENS


def _as_exact(value: object) -> fmpq | None:
    """Convert an exact integer/rational Python or flint value to fmpq; reject bool."""
    if isinstance(value, bool):
        raise TypeError("bool is not a numeric value")
    if isinstance(value, fmpq):
        return value
    if isinstance(value, (int, fmpz)):
        return fmpq(value)
    if isinstance(value, Fraction):
        return fmpq(value.numerator, value.denominator)
    return None


def _as_acb(value: object) -> acb:
    exact = _as_exact(value)
    if exact is not None:
        return acb(exact)
    if isinstance(value, acb):
        return value
    if isinstance(value, (arb, float, complex)):
        return acb(value)
    if isinstance(value, Decimal):
        return acb(arb(str(value)))
    raise TypeError(f"unsupported numeric type: {type(value).__name__}")


def _exact_turns(value: object, half_turn: int) -> fmpq | None:
    """Reduce exact multiples of half_turn modulo 2 so large DEG/GRAD angles stay exact."""
    exact = _as_exact(value)
    if exact is None:
        return None
    turns = exact / half_turn
    return turns - 2 * (turns / 2).floor()


def _trig_namespace(unit: calc_native.AngleUnit) -> dict[str, Callable[[object], acb]]:
    if unit == calc_native.AngleUnit.RAD:
        return {
            "sin": lambda x: _as_acb(x).sin(),
            "cos": lambda x: _as_acb(x).cos(),
            "tan": lambda x: _as_acb(x).tan(),
            "asin": lambda x: _as_acb(x).asin(),
            "acos": lambda x: _as_acb(x).acos(),
            "atan": lambda x: _as_acb(x).atan(),
            "polar": lambda x: (acb(0, 1) * _as_acb(x)).exp(),
        }
    half = DEG_HALF_TURN if unit == calc_native.AngleUnit.DEG else GRAD_HALF_TURN

    def reduced(x: object) -> acb:
        exact = _exact_turns(x, half)
        return acb(exact) if exact is not None else _as_acb(x) / half

    scale = half / arb.pi()
    return {
        "sin": lambda x: reduced(x).sin_pi(),
        "cos": lambda x: reduced(x).cos_pi(),
        "tan": lambda x: reduced(x).tan_pi(),
        "asin": lambda x: _as_acb(x).asin() * scale,
        "acos": lambda x: _as_acb(x).acos() * scale,
        "atan": lambda x: _as_acb(x).atan() * scale,
        "polar": lambda x: reduced(x).exp_pi_i(),
    }


def _eval_namespace(unit: calc_native.AngleUnit) -> dict[str, object]:
    """Namespace built at active ctx.dps so constants hold full working precision."""
    return {
        "acb": acb,
        "arb": arb,
        "fmpq": fmpq,
        "fmpz": fmpz,
        "Fraction": Fraction,
        "Decimal": Decimal,
        "math": math,
        "pi": arb.pi(),
        "e": arb.const_e(),
        "tau": 2 * arb.pi(),
        "phi": (1 + arb(5).sqrt()) / 2,
        "i": acb(0, 1),
        **_trig_namespace(unit),
        "sinh": lambda x: _as_acb(x).sinh(),
        "cosh": lambda x: _as_acb(x).cosh(),
        "tanh": lambda x: _as_acb(x).tanh(),
        "asinh": lambda x: _as_acb(x).asinh(),
        "acosh": lambda x: _as_acb(x).acosh(),
        "atanh": lambda x: _as_acb(x).atanh(),
        "exp": lambda x: _as_acb(x).exp(),
        "ln": lambda x: _as_acb(x).log(),
        "log10": lambda x: _as_acb(x).log() / arb.const_log10(),
        "sqrt": lambda x: _as_acb(x).sqrt(),
        "cbrt": lambda x: _as_acb(x) ** fmpq(1, 3),
        "gamma": lambda x: _as_acb(x).gamma(),
    }


_BINOPS: dict[type[ast.operator], Callable[..., object]] = {
    ast.Add: operator.add,
    ast.Sub: operator.sub,
    ast.Mult: operator.mul,
    ast.Div: operator.truediv,
    ast.FloorDiv: operator.floordiv,
    ast.Mod: operator.mod,
    ast.Pow: operator.pow,
}
_UNOPS: dict[type[ast.unaryop], Callable[..., object]] = {
    ast.UAdd: operator.pos,
    ast.USub: operator.neg,
}


def _eval_node(node: ast.AST, ns: Mapping[str, object]) -> object:
    match node:
        case ast.Expression(body=body):
            return _eval_node(body, ns)
        case ast.Constant(value=int() | float() | complex() | str() as val) if not isinstance(
            val, bool
        ):
            return val
        case ast.Name(id=name):
            if name not in ns:
                raise ProbeError(f"unknown name {name!r}")
            return ns[name]
        case ast.UnaryOp(op=op, operand=operand) if type(op) in _UNOPS:
            return _UNOPS[type(op)](_eval_node(operand, ns))
        case ast.BinOp(left=left, op=op, right=right) if type(op) in _BINOPS:
            return _BINOPS[type(op)](_eval_node(left, ns), _eval_node(right, ns))
        case ast.Attribute(value=value, attr=attr):
            if attr.startswith("_"):
                raise ProbeError(f"private attribute {attr!r} is not allowed")
            return getattr(_eval_node(value, ns), attr)
        case ast.Call(func=func, args=args, keywords=keywords):
            if keywords:
                raise ProbeError("keyword arguments are not supported")
            callee = _eval_node(func, ns)
            if not callable(callee):
                raise ProbeError(f"{type(callee).__name__} object is not callable")
            return callee(*(_eval_node(arg, ns) for arg in args))
        case _:
            raise ProbeError(f"unsupported expression syntax: {type(node).__name__}")


def _normalize_ref(value: object) -> Ref:
    exact = _as_exact(value)
    if exact is not None:
        return exact
    if isinstance(value, (acb, arb, float, complex, Decimal)):
        return _as_acb(value)
    raise TypeError(f"unsupported result type: {type(value).__name__}")


def eval_flint(expr: str, unit: calc_native.AngleUnit, digits: int = DEFAULT_DIGITS) -> Ref:
    """Evaluate a raw Python/python-flint expression directly at digits working precision."""
    if not expr.strip():
        raise ProbeError("empty reference expression")
    try:
        tree = ast.parse(expr, mode="eval")
        with ctx.workdps(digits):
            return _normalize_ref(_eval_node(tree, _eval_namespace(unit)))
    except ProbeError:
        raise
    except Exception as error:
        raise ProbeError(f"cannot evaluate {expr!r}: {error}") from error


def is_finite_ref(value: Ref) -> bool:
    return True if isinstance(value, fmpq) else bool(value.is_finite())


def is_wide_zero(value: Ref) -> bool:
    """Whether a finite inexact ball part straddles zero, so cancellation hid its digits."""
    return isinstance(value, acb) and any(
        part.is_finite() and not part.is_exact() and part.contains(0)
        for part in (value.real, value.imag)
    )


def format_ref(value: Ref, digits: int) -> str:
    """Exact fraction text for short fmpq, or digits decimal places for balls and huge fmpq."""
    if isinstance(value, fmpq):
        exact = str(value)
        if len(exact) <= digits + 2:
            return exact
        with ctx.workdps(digits):
            return arb(value).str(digits, radius=False)
    if value.imag.is_zero():
        return value.real.str(digits, radius=False)
    return value.str(digits, radius=False)


def double_of(value: Ref, digits: int = DEFAULT_DIGITS) -> float | complex | None:
    """The certified nearest IEEE-754 double(s), or None when an acb ball's ends disagree."""
    if isinstance(value, fmpq):
        try:
            return float(Fraction(int(value.p), int(value.q)))
        except OverflowError:
            return -math.inf if value < 0 else math.inf
    with ctx.workdps(max(int(ctx.dps), digits)):
        parts: list[float] = []
        for part in (value.real, value.imag):
            low, high = float(part.lower()), float(part.upper())
            if low != high:
                return None
            parts.append(0.0 if low == 0.0 else low)
        return parts[0] if value.imag.is_zero() else complex(parts[0], parts[1])


def fraction_of(text: str) -> fmpq:
    """An integer or p/q text read as an exact fmpq."""
    exact = Fraction(text)
    return fmpq(exact.numerator, exact.denominator)


def finite_decimal_of(text: str) -> arb | None:
    """Read a BigReal decimal directly via arb(); None only on inf/nan, ValueError on bad syntax."""
    stripped = text.strip()
    if not stripped:
        raise ValueError("empty decimal operand")
    if any(marker in stripped for marker in _BALL_MARKERS):
        raise ValueError(f"ball literal is not a decimal value: {text!r}")
    if len(stripped) >= 2 and stripped[0] in "+-" and stripped[1] in "+-":
        raise ValueError(f"repeated sign in decimal value: {text!r}")
    if is_non_finite_token(stripped):
        return None
    ball = arb(stripped)
    return ball if ball.is_finite() else None


def finite_big_complex_of(text: str) -> acb | None:
    """Read a BigComplex text (RE+IMi, IMi or RE); None on inf/nan, ValueError on bad syntax."""
    stripped = text.strip()
    if not stripped:
        raise ValueError("empty BigComplex operand")
    if stripped[-1] not in I_UNIT_CHARS:
        real_only = finite_decimal_of(stripped)
        return acb(real_only) if real_only is not None else None
    body = stripped[:-1]
    signs = [idx for idx in range(1, len(body)) if body[idx] in "+-" and body[idx - 1] not in "eE"]
    split = signs[-1] if signs else 0
    real = finite_decimal_of(body[:split]) if split else arb(0)
    imag_text = body[split:]
    if imag_text in ("", "+"):
        imag: arb | None = arb(1)
    elif imag_text == "-":
        imag = arb(-1)
    else:
        imag = finite_decimal_of(imag_text)
    if real is None or imag is None:
        return None
    return acb(real, imag)
