#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Pure numeric grading against python-flint references and all-layer table comparison.

Usage (CLI):
  scripts/probe grade out.txt --expected "fmpq(1, 3)" [--digits N] [--unit UNIT]
  scripts/probe grade old.txt new.txt [--expected EXPR] [--digits N] [--unit UNIT]
"""

from __future__ import annotations

import math
import re
import struct
from collections import Counter
from collections.abc import Iterable, Sequence
from dataclasses import dataclass
from enum import StrEnum
from typing import assert_never

import calc_native
from flint import acb, arb, ctx, fmpq

from probes.flint_ref import (
    GradeStatus,
    Ref,
    ball_of,
    double_of,
    eval_flint,
    finite_big_complex_of,
    finite_decimal_of,
    format_ref,
    fraction_of,
    is_finite_ref,
    is_non_finite_token,
    is_wide_zero,
)
from probes.rows import (
    DEFAULT_DIGITS,
    VALUE_LAYERS,
    Column,
    ExtraCell,
    Layer,
    OperandKind,
    ProbeError,
    Row,
    ValueType,
)
from tcalc.app_state import START_ANGLE_UNIT
from tcalc.core.constants import I_UNIT_CHARS

RESIDUAL_DIGITS = 3
MAGNITUDE_BITS = (1 << 63) - 1  # a double's bits without the sign
HISTOGRAM_TOP = 9  # the last bucket holds every count from here up
MAX_DOUBLE_SIG_DIGITS = 17

# Layer.APPLY keys by operand_input, so distinct inputs with identical final ops may repeat it
_UNIQUE_VALUE_LAYERS: frozenset[Layer] = VALUE_LAYERS - {Layer.APPLY}

_PREFIX_TYPES: dict[OperandKind, ValueType] = {
    OperandKind.INT: ValueType.INT,
    OperandKind.DBL: ValueType.FLOAT,
    OperandKind.CX: ValueType.COMPLEX,
    OperandKind.RAT: ValueType.RATIONAL,
    OperandKind.BIG: ValueType.BIG_REAL,
    OperandKind.BIGCX: ValueType.BIG_COMPLEX,
    OperandKind.BIGINT: ValueType.BIG_INT,
}
_INT_RE = re.compile(r"^[+-]?\d+$")
_DEC_RE = re.compile(r"^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?$")


class CompareVerdict(StrEnum):
    """Outcome of comparing one graded row pair between two runs."""

    SAME = "same"
    BETTER = "better"
    WORSE = "worse"
    CHANGED = "changed"
    UNPAIRED = "unpaired"


def _place(value: float) -> int:
    """The double's place among all doubles, so two places differ by the doubles between them."""
    bits = int.from_bytes(struct.pack("<d", value), "little", signed=True)
    return bits if bits >= 0 else -(bits & MAGNITUDE_BITS)


def ulps(got: float, want: float) -> int | None:
    """How many doubles apart got is from want; None when an inf or nan leaves no distance."""
    if not (math.isfinite(got) and math.isfinite(want)):
        return None
    if got == want:
        return 0
    return abs(_place(got) - _place(want))


@dataclass(frozen=True)
class Grade:
    expected: str
    error: str
    ulps: int | None
    abs_error: arb | None = None


_UNGRADED = Grade("", GradeStatus.NOT_GRADED, None)


def _arb_text(part: arb) -> str:
    """Format an arb without printing bogus '0e...' when a ball straddles zero or lacks accuracy."""
    if part.is_zero():
        return "0"
    if not part.contains(0):
        plain = part.str(RESIDUAL_DIGITS, radius=False)
        if not plain.startswith(("0e", "-0e")):
            return plain
    return part.str(RESIDUAL_DIGITS)


def _ball_text(ball: arb | acb) -> str:
    """Format an arb or acb residual part-by-part so zero-straddling parts show certified bounds."""
    if isinstance(ball, arb):
        return _arb_text(ball)
    if ball.imag.is_zero():
        return _arb_text(ball.real)
    if ball.real.is_zero():
        return f"{_arb_text(ball.imag)}j"
    imag = _arb_text(ball.imag)
    if imag.startswith("-"):
        return f"{_arb_text(ball.real)} - {imag[1:]}j"
    return f"{_arb_text(ball.real)} + {imag}j"


def _expected_text(reference: Ref, digits: int) -> str:
    if isinstance(reference, fmpq):
        return format_ref(reference, digits)
    double = double_of(reference, digits)
    return repr(double) if double is not None else reference.str(RESIDUAL_DIGITS)


def _double_grade(got: complex, reference: Ref, digits: int) -> Grade:
    if not (math.isfinite(got.real) and math.isfinite(got.imag)):
        return Grade(_expected_text(reference, digits), GradeStatus.NOT_FINITE, None)
    ref_ball = ball_of(reference)
    residual = acb(got) - ref_ball
    err_mag = abs(residual).real
    want = double_of(reference, digits)
    if want is None:
        if not ref_ball.contains(acb(got)):
            return Grade(
                _expected_text(reference, digits), f"off by {_ball_text(residual)}", None, err_mag
            )
        return Grade(_expected_text(reference, digits), GradeStatus.NO_SINGLE_DOUBLE, None)
    want_c = complex(want)
    if not (math.isfinite(want_c.real) and math.isfinite(want_c.imag)):
        return Grade(repr(want), GradeStatus.NOT_FINITE, None)
    if want_c == 0j and got != 0j:
        return Grade(repr(want), f"off by {_ball_text(residual)}", None, err_mag)
    parts: list[tuple[float, float, arb]] = [(got.real, want_c.real, residual.real)]
    if want_c.imag or got.imag:
        parts.append((got.imag, want_c.imag, residual.imag))
    labels: list[str] = []
    measured: list[int] = []
    has_zero_off = False
    for got_part, want_part, res_part in parts:
        if want_part == 0.0 and got_part != 0.0:
            labels.append(f"off by {_arb_text(res_part)}")
            has_zero_off = True
            continue
        count = ulps(got_part, want_part)
        if count is None:
            return Grade(repr(want), GradeStatus.NOT_FINITE, None)
        labels.append(f"{count} ulp")
        measured.append(count)
    return Grade(repr(want), ", ".join(labels), None if has_zero_off else max(measured), err_mag)


def _exact_grade(got: fmpq, reference: Ref, digits: int) -> Grade:
    if isinstance(reference, fmpq):
        diff = got - reference
        return Grade(
            format_ref(reference, digits),
            GradeStatus.EXACT if diff == 0 else f"off by {diff}",
            None,
            arb(0) if diff == 0 else abs(acb(diff)).real,
        )
    if is_wide_zero(reference) and reference.contains(acb(got)):
        return Grade(reference.str(RESIDUAL_DIGITS), GradeStatus.REFERENCE_TOO_WIDE, None)
    if reference.contains(acb(got)):
        return Grade(_expected_text(reference, digits), GradeStatus.EXACT, None, arb(0))
    diff_ball = acb(got) - reference
    return Grade(
        _expected_text(reference, digits),
        f"off by {_ball_text(diff_ball)}",
        None,
        abs(diff_ball).real,
    )


def _big_grade(text: str, reference: Ref, digits: int, *, is_complex: bool) -> Grade:
    """Grade BigReal or BigComplex purely in python-flint (never via Boost subtraction)."""
    got: arb | acb | None = finite_big_complex_of(text) if is_complex else finite_decimal_of(text)
    exact = ball_of(reference)
    show_complex = is_complex or not exact.imag.is_zero()
    if is_wide_zero(exact):
        expected = exact.str(RESIDUAL_DIGITS)
    elif show_complex:
        expected = exact.str(digits, radius=False)
    else:
        expected = exact.real.str(digits, radius=False)
    if got is None:
        return Grade(expected, GradeStatus.NOT_FINITE, None)
    got_ball = ball_of(got)
    if is_wide_zero(exact) and exact.contains(got_ball):
        return Grade(expected, GradeStatus.REFERENCE_TOO_WIDE, None)
    residual = got_ball - exact
    parts = (
        ((residual.real, exact.real), (residual.imag, exact.imag))
        if show_complex
        else ((residual.real, exact.real),)
    )
    relative = [
        abs(off) / abs(want) if not want.contains(0) else abs(off)
        for off, want in parts
        if not (want.is_zero() and off.is_zero())
    ]
    rel_text = ", ".join(_arb_text(part) for part in relative) if relative else "0"
    return Grade(
        expected, f"residual {_ball_text(residual)} rel {rel_text}", None, abs(residual).real
    )


def _parse_float(text: str) -> float:
    stripped = text.strip()
    if stripped.lstrip("+-").lower().startswith("0x"):
        return float.fromhex(stripped)
    return float(stripped)


def _parse_complex(text: str) -> complex:
    stripped = text.strip()
    if "," in stripped:
        real_text, _, imag_text = stripped.partition(",")
        if "," in imag_text:
            raise ValueError(f"expected RE,IM complex value, got {text!r}")
        return complex(_parse_float(real_text), _parse_float(imag_text))
    return complex(stripped.replace(" ", ""))


def _significant_digits(decimal_text: str) -> int:
    mantissa = decimal_text.lstrip("+-").split("e")[0].split("E")[0].replace(".", "")
    return len(mantissa.lstrip("0"))


def infer_got_type(raw: str) -> tuple[ValueType, str]:
    """Resolve --got VALUE into (ValueType, value_text) via OperandKind prefix or bare syntax."""
    stripped = raw.strip()
    if not stripped:
        raise ProbeError("--got value is empty")
    if ":" in stripped:
        prefix, _, rest = stripped.partition(":")
        try:
            kind = OperandKind(prefix)
        except ValueError:
            kind = None
        value_type = _PREFIX_TYPES.get(kind) if kind is not None else None
        if value_type is None:
            valid = ", ".join(f"{item}:" for item in _PREFIX_TYPES)
            raise ProbeError(f"unknown --got prefix {prefix + ':'!r}; valid prefixes: {valid}")
        if not rest.strip():
            raise ProbeError(f"--got {raw!r} has no value after {prefix}:")
        return value_type, rest.strip()
    if is_non_finite_token(stripped):
        return ValueType.FLOAT, stripped
    if "j" in stripped.lower():
        return ValueType.COMPLEX, stripped
    if stripped[-1] in I_UNIT_CHARS:
        return ValueType.BIG_COMPLEX, stripped
    if "/" in stripped:
        return ValueType.RATIONAL, stripped
    if _INT_RE.match(stripped):
        return ValueType.INT, stripped
    if stripped.lstrip("+-").lower().startswith("0x"):
        return ValueType.FLOAT, stripped
    if _DEC_RE.match(stripped):
        sig = _significant_digits(stripped)
        as_float = float(stripped)
        if (
            sig <= MAX_DOUBLE_SIG_DIGITS
            and math.isfinite(as_float)
            and (as_float != 0.0 or sig == 0)
        ):
            return ValueType.FLOAT, stripped
        return ValueType.BIG_REAL, stripped
    raise ProbeError(
        f"cannot infer value type for --got {raw!r}; "
        f"prefix with one of {', '.join(f'{k}:' for k in _PREFIX_TYPES)}"
    )


def measure_value(type_label: str, value_text: str, reference: Ref, digits: int) -> Grade:
    """Measure one scalar value against a flint reference at digits precision."""
    try:
        kind = ValueType(type_label)
    except ValueError:
        return _UNGRADED
    if kind in (ValueType.STR, ValueType.FMPQ, ValueType.ACB):
        return _UNGRADED
    with ctx.workdps(digits):
        if not is_finite_ref(reference):
            return Grade(format_ref(reference, digits), GradeStatus.NOT_FINITE, None)
        try:
            match kind:
                case ValueType.FLOAT:
                    return _double_grade(complex(_parse_float(value_text)), reference, digits)
                case ValueType.COMPLEX:
                    return _double_grade(_parse_complex(value_text), reference, digits)
                case ValueType.INT | ValueType.BIG_INT:
                    return _exact_grade(fmpq(int(value_text.strip())), reference, digits)
                case ValueType.RATIONAL:
                    return _exact_grade(fraction_of(value_text), reference, digits)
                case ValueType.BIG_REAL:
                    return _big_grade(value_text, reference, digits, is_complex=False)
                case ValueType.BIG_COMPLEX:
                    return _big_grade(value_text, reference, digits, is_complex=True)
                case _:
                    assert_never(kind)
        except (ValueError, ZeroDivisionError) as error:
            raise ProbeError(f"cannot read {type_label} value {value_text!r}: {error}") from error


def grade_rows(
    rows: Sequence[Row],
    expected_expr: str,
    unit: calc_native.AngleUnit,
    digits: int = DEFAULT_DIGITS,
) -> list[Row]:
    """Attach expected and error columns to every VALUE_LAYERS row against expected_expr."""
    with ctx.workdps(digits):
        reference = eval_flint(expected_expr, unit, digits)
        result: list[Row] = []
        for row in rows:
            if row.layer not in VALUE_LAYERS:
                result.append(row)
                continue
            grade = measure_value(row.type, row.value, reference, digits)
            result.append(
                row.with_extra(
                    ExtraCell(Column.EXPECTED, grade.expected),
                    ExtraCell(Column.ERROR, grade.error),
                )
            )
        return result


def _histogram(grades: Iterable[Grade]) -> str:
    counts = Counter(min(g.ulps, HISTOGRAM_TOP) for g in grades if g.ulps is not None)
    return " ".join(
        [
            *(f"{n}:{counts[n]}" for n in range(HISTOGRAM_TOP)),
            f"{HISTOGRAM_TOP}+:{counts[HISTOGRAM_TOP]}",
        ]
    )


type RowKey = tuple[str, Layer, int]


def _index_rows(rows: Sequence[Row]) -> dict[RowKey, Row]:
    """Index all rows by (input, layer, occurrence), enforcing uniqueness on expression-keyed value layers."""
    counts: Counter[tuple[str, Layer]] = Counter()
    indexed: dict[RowKey, Row] = {}
    repeated_value: list[tuple[str, Layer]] = []
    for row in rows:
        base = (row.input, row.layer)
        occ = counts[base]
        counts[base] += 1
        if row.layer in _UNIQUE_VALUE_LAYERS and occ > 0:
            repeated_value.append(base)
        indexed[(row.input, row.layer, occ)] = row
    if repeated_value:
        raise ProbeError(f"a run holds the same input and layer twice: {repeated_value}")
    return indexed


def _grade_verdict(old: Grade, new: Grade) -> CompareVerdict:
    if old.ulps is not None and new.ulps is not None:
        if new.ulps < old.ulps:
            return CompareVerdict.BETTER
        if new.ulps > old.ulps:
            return CompareVerdict.WORSE
        return CompareVerdict.SAME
    if old.abs_error is not None and new.abs_error is not None:
        if new.abs_error < old.abs_error:
            return CompareVerdict.BETTER
        if new.abs_error > old.abs_error:
            return CompareVerdict.WORSE
    return CompareVerdict.SAME


def compare(
    old: Sequence[Row],
    new: Sequence[Row],
    *,
    expected_expr: str | None = None,
    unit: calc_native.AngleUnit = START_ANGLE_UNIT,
    digits: int = DEFAULT_DIGITS,
) -> str:
    """Compare two probe tables across all layers; optionally grade value layers against expected_expr."""
    old_rows, new_rows = _index_rows(old), _index_rows(new)
    tallies: Counter[CompareVerdict] = Counter()
    details: list[str] = []
    old_grades: dict[RowKey, Grade] = {}
    new_grades: dict[RowKey, Grade] = {}

    with ctx.workdps(digits):
        reference = eval_flint(expected_expr, unit, digits) if expected_expr is not None else None
        if reference is not None:
            old_grades = {
                k: measure_value(r.type, r.value, reference, digits)
                for k, r in old_rows.items()
                if r.layer in VALUE_LAYERS
            }
            new_grades = {
                k: measure_value(r.type, r.value, reference, digits)
                for k, r in new_rows.items()
                if r.layer in VALUE_LAYERS
            }
        for key in sorted(old_rows.keys() & new_rows.keys()):
            old_row, new_row = old_rows[key], new_rows[key]
            if (old_row.type, old_row.value) == (new_row.type, new_row.value):
                tallies[CompareVerdict.SAME] += 1
                continue
            if reference is not None and key in old_grades and key in new_grades:
                verdict = _grade_verdict(old_grades[key], new_grades[key])
                if verdict in (CompareVerdict.BETTER, CompareVerdict.WORSE):
                    tallies[verdict] += 1
                    details.append(
                        f"{verdict}  {old_row.input}  {old_row.layer}  "
                        f"{old_grades[key].error} -> {new_grades[key].error}"
                    )
                    continue
            tallies[CompareVerdict.CHANGED] += 1
            details.append(
                f"{CompareVerdict.CHANGED}  {old_row.input}  {old_row.layer}  "
                f"{old_row.type} {old_row.value} -> {new_row.type} {new_row.value}"
            )

    unpaired = sorted(set(old_rows) ^ set(new_rows))
    lines = [
        f"{CompareVerdict.SAME} {tallies[CompareVerdict.SAME]} "
        f"{CompareVerdict.CHANGED} {tallies[CompareVerdict.CHANGED]} "
        f"{CompareVerdict.UNPAIRED} {len(unpaired)}"
    ]
    if expected_expr is not None:
        lines.extend(
            [
                f"old  ulp {_histogram(old_grades.values())}",
                f"new  ulp {_histogram(new_grades.values())}",
                f"{CompareVerdict.BETTER} {tallies[CompareVerdict.BETTER]} "
                f"{CompareVerdict.WORSE} {tallies[CompareVerdict.WORSE]}",
            ]
        )
    lines.extend(details)
    lines.extend(f"{CompareVerdict.UNPAIRED}  {text}  {layer}" for text, layer, _ in unpaired)
    return "\n".join(lines)
