#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""probe ref: standalone python-flint reference values and nearest IEEE-754 doubles.

Evaluates raw Python/python-flint expressions directly at --digits working
precision (no TCalc parsing, no literal rewriting).

Examples:
  scripts/probe ref "fmpq(1, 3)" "exp(70)" "atanh(10**400 + i)" --digits 30
  scripts/probe ref "sin(30)" --unit deg --digits 30
  scripts/probe ref "ln(fmpq(4, 3)) / ln(3)" --got "0.26185950714291484"
"""

from __future__ import annotations

import math

import calc_native
from flint import ctx

from probes.flint_ref import (
    GradeStatus,
    Ref,
    double_of,
    eval_flint,
    format_ref,
    is_finite_ref,
    is_wide_zero,
)
from probes.grade import infer_got_type, measure_value
from probes.options import Input, Options, read_inputs
from probes.rows import (
    Column,
    ExtraCell,
    Layer,
    ProbeError,
    Row,
    ValueType,
    format_rows,
    probe_error_row,
    type_name,
)


def _double_text(value: float | complex | None) -> str:
    if value is None:
        return GradeStatus.NO_SINGLE_DOUBLE
    if isinstance(value, complex):
        return (
            repr(value)
            if math.isfinite(value.real) and math.isfinite(value.imag)
            else GradeStatus.NOT_FINITE
        )
    return repr(value) if math.isfinite(value) else GradeStatus.NOT_FINITE


def _got_cells(got: str | None, reference: Ref, digits: int) -> tuple[ExtraCell, ...]:
    if got is None:
        return ()
    got_type, got_text = infer_got_type(got)
    result = measure_value(got_type, got_text, reference, digits)
    return (ExtraCell(Column.GOT, got), ExtraCell(Column.ERROR, result.error))


def _status_row(
    text: str,
    status: GradeStatus,
    unit: calc_native.AngleUnit,
    extra: tuple[ExtraCell, ...],
) -> Row:
    return Row(
        text,
        Layer.REF,
        ValueType.STR,
        status,
        (ExtraCell(Column.UNIT, unit.name), ExtraCell(Column.DOUBLE, ""), *extra),
    )


def ref_rows(
    text: str,
    unit: calc_native.AngleUnit,
    digits: int,
    beside: tuple[ExtraCell, ...] = (),
    got: str | None = None,
) -> list[Row]:
    """Compute python-flint's reference value for one raw expression at digits precision."""
    with ctx.workdps(digits):
        reference = eval_flint(text, unit, digits)
        trailing = (*_got_cells(got, reference, digits), *beside)
        if not is_finite_ref(reference):
            return [_status_row(text, GradeStatus.NOT_FINITE, unit, trailing)]
        wide_zero = is_wide_zero(reference)
        double = double_of(reference, digits)
        if wide_zero and double is None:
            return [_status_row(text, GradeStatus.REFERENCE_TOO_WIDE, unit, trailing)]
        shown = reference.str(digits) if wide_zero else format_ref(reference, digits)
        return [
            Row(
                text,
                Layer.REF,
                type_name(reference),
                shown,
                (
                    ExtraCell(Column.UNIT, unit.name),
                    ExtraCell(Column.DOUBLE, _double_text(double)),
                    *trailing,
                ),
            )
        ]


def _input_rows(one: Input, options: Options) -> list[Row]:
    try:
        return ref_rows(one.text, options.unit, options.digits, one.beside, options.got)
    except ProbeError as error:
        return [probe_error_row(one.text, error)]


def run(options: Options) -> int:
    inputs = read_inputs(options)
    if options.got is not None and len(inputs) != 1:
        raise ProbeError("--got takes exactly one input expression")
    rows = [row for one in inputs for row in _input_rows(one, options)]
    print(format_rows(rows), end="")
    return 0
