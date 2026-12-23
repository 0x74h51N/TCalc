#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The value row every probe prints and the grader reads back."""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass, replace
from enum import StrEnum
from typing import assert_never

import calc_native

from tcalc.core.utils import CalcValue, collection_text

DEFAULT_DIGITS = 80


class ProbeError(Exception):
    """A failure the user of a probe can fix; printed as a message, not a trace."""


class CommandName(StrEnum):
    """Closed set of scripts/probe subcommand names."""

    EVAL = "eval"
    LAYERS = "layers"
    EDITOR = "editor"
    RENDER = "render"
    PAINT = "paint"
    SHOT = "shot"
    GRADE = "grade"
    REF = "ref"


class Layer(StrEnum):
    """Where in TCalc a row's value was read, in the order a case passes through them."""

    EDITOR = "editor"
    LITERAL = "literal"
    TOKENS = "tokens"
    FLAT = "flat"
    RPN = "rpn"
    NODES = "nodes"
    SPLIT = "split"
    EVAL = "eval"
    BINDING = "binding"
    APPLY = "apply"
    DISPLAY = "display"
    WRITTEN = "written"
    ROUND_TRIP = "round trip"
    TREE = "tree"
    REF = "ref"
    # native_probe's own layers
    TOKENIZE = "tokenize"
    NORMALIZE = "normalize"
    SHUNTING_YARD = "shunting_yard"
    IN = "in"
    PROMOTE_BIG = "promote_big"
    COERCE = "coerce"
    PROMOTE_COMPLEX = "promote_complex"
    KERNEL = "kernel"
    BOOST = "boost"
    LOG = "log"
    PAINT = "paint"
    # an input the probe itself could not read, so the inputs after it still run
    PROBE = "probe"


VALUE_LAYERS: frozenset[Layer] = frozenset(
    {Layer.LITERAL, Layer.EVAL, Layer.BINDING, Layer.APPLY, Layer.KERNEL}
)


class Column(StrEnum):
    """Standard column names shared across probe tables."""

    INPUT = "input"
    LAYER = "layer"
    TYPE = "type"
    VALUE = "value"
    UNIT = "unit"
    PLAIN = "plain"
    DOUBLE = "double"
    GOT = "got"
    EXPECTED = "expected"
    ERROR = "error"


class ValueType(StrEnum):
    """Known scalar, reference and text type labels written in the type column."""

    INT = "int"
    FLOAT = "float"
    COMPLEX = "complex"
    RATIONAL = "Rational"
    BIG_REAL = "BigReal"
    BIG_COMPLEX = "BigComplex"
    BIG_INT = "BigInt"
    STR = "str"
    FMPQ = "fmpq"
    ACB = "acb"


class OperandKind(StrEnum):
    """native_probe's operand prefixes, so a row's input pastes back as its arguments."""

    INT = "int"
    DBL = "dbl"
    RAT = "rat"
    BIG = "big"
    CX = "cx"
    BIGCX = "bigcx"
    BIGINT = "bigint"
    LIST = "list"


@dataclass(frozen=True)
class ExtraCell:
    """One named extra column cell attached to a probe row."""

    column: str
    value: str


@dataclass(frozen=True)
class Row:
    input: str
    layer: Layer
    type: str
    value: str
    # open to dynamic test.* columns alongside Column members
    extra: tuple[ExtraCell, ...] = ()

    def extra_value(self, column: Column | str, default: str = "") -> str:
        # last cell wins, matching format_rows's dict construction when a column is updated
        for cell in reversed(self.extra):
            if cell.column == column:
                return cell.value
        return default

    def with_extra(self, *cells: ExtraCell) -> Row:
        return replace(self, extra=(*self.extra, *cells))


FIXED_COLUMNS: tuple[Column, ...] = (Column.INPUT, Column.LAYER, Column.TYPE, Column.VALUE)


def filter_layer(rows: Sequence[Row], only: Layer | None) -> list[Row]:
    """Filter rows to a single layer when --only is set, keeping Layer.PROBE error rows."""
    if only is None:
        return list(rows)
    return [row for row in rows if row.layer in (only, Layer.PROBE)]


def type_name(value: object) -> str:
    return type(value).__name__


def _operand_kind(value: CalcValue) -> OperandKind:
    match value:
        case bool():
            raise TypeError("unsupported CalcValue type: bool")
        case int():
            return OperandKind.INT
        case float():
            return OperandKind.DBL
        case complex():
            return OperandKind.CX
        case calc_native.Rational():
            return OperandKind.RAT
        case calc_native.BigReal():
            return OperandKind.BIG
        case calc_native.BigComplex():
            return OperandKind.BIGCX
        case calc_native.BigInt():
            return OperandKind.BIGINT
        case calc_native.Collection():
            return OperandKind.LIST
        case _:
            assert_never(value)


def _format_value(value: CalcValue, *, exact: bool) -> str:
    match value:
        case bool():
            raise TypeError("unsupported CalcValue type: bool")
        case int():
            return str(value)
        case float():
            return value.hex() if exact else repr(value)
        case complex():
            return f"{value.real.hex()},{value.imag.hex()}" if exact else repr(value)
        case calc_native.Rational():
            return f"{value.numerator}/{value.denominator}"
        case calc_native.BigReal() | calc_native.BigComplex():
            # Boost's str(0): every digit the value holds
            return calc_native.decimal_text(value, 0)
        case calc_native.BigInt():
            return str(value)
        case calc_native.Collection():
            if exact:
                # no space, so the list stays one operand word
                return collection_text(value, exact_text, ",")
            return collection_text(value, value_text)
        case _:
            assert_never(value)


def exact_text(value: CalcValue) -> str:
    """The value as it is held, so reading the text back gives the same value."""
    return _format_value(value, exact=True)


def value_text(value: CalcValue) -> str:
    return _format_value(value, exact=False)


def angle_unit(name: str) -> calc_native.AngleUnit:
    units = calc_native.AngleUnit.__members__
    if name not in units:
        raise ProbeError(f"no angle unit {name!r}; the units are {', '.join(units)}")
    return units[name]


def value_row(text: str, layer: Layer, value: CalcValue, unit: calc_native.AngleUnit) -> Row:
    """A value as TCalc gave it, with the angle unit it was computed in."""
    return Row(
        text, layer, type_name(value), value_text(value), (ExtraCell(Column.UNIT, unit.name),)
    )


def error_row(text: str, layer: Layer, error: Exception, unit: calc_native.AngleUnit) -> Row:
    """An error in place of a value: its class, and its message as the value."""
    return Row(text, layer, type_name(error), str(error), (ExtraCell(Column.UNIT, unit.name),))


def probe_error_row(text: str, error: ProbeError) -> Row:
    return Row(text, Layer.PROBE, type_name(error), str(error))


def text_row(text: str, layer: Layer, value: str) -> Row:
    return Row(text, layer, ValueType.STR, value)


def operand_input(op_symbol: str, operands: Sequence[CalcValue]) -> str:
    """The op and its operands in native_probe's operand form, pasteable as its arguments."""
    return " ".join(
        [op_symbol, *(f"{_operand_kind(value)}:{exact_text(value)}" for value in operands)]
    )


def _header(rows: Sequence[Row]) -> list[str]:
    """The row fields, then each extra column in the order it first appears."""
    extras = dict.fromkeys(cell.column for row in rows for cell in row.extra)
    fixed = [str(col) for col in FIXED_COLUMNS]
    return [*fixed, *(name for name in extras if name not in FIXED_COLUMNS)]


def _cells(row: Row, header: Sequence[str]) -> list[str]:
    extra = {cell.column: cell.value for cell in row.extra}
    fixed = [row.input, str(row.layer), row.type, row.value]
    cells = fixed + [extra.get(name, "") for name in header[len(FIXED_COLUMNS) :]]
    # a wrapped label's text can hold CR/LF, which would split the row in two
    return [cell.replace("\r", "\\r").replace("\n", "\\n") for cell in cells]


def format_rows(rows: Sequence[Row]) -> str:
    header = _header(rows)
    table = [header, *(_cells(row, header) for row in rows)]
    widths = [max(len(line[i]) for line in table) for i in range(len(header))]
    lines = ("  ".join(c.ljust(w) for c, w in zip(line, widths, strict=True)) for line in table)
    return "".join(line.rstrip() + "\n" for line in lines)


def _column_starts(header_line: str) -> list[int]:
    # format_rows puts at least two spaces between columns and none inside a header name
    return [
        i
        for i, char in enumerate(header_line)
        if char != " " and (i == 0 or header_line[i - 1] == " ")
    ]


def _row(line: str, bounds: Sequence[tuple[int, int | None]], header: Sequence[str]) -> Row:
    cells = [line[start:end].strip() for start, end in bounds]
    input_cell, layer_cell, type_cell, value_cell = cells[: len(FIXED_COLUMNS)]
    extra = tuple(
        ExtraCell(col, val)
        for col, val in zip(header[len(FIXED_COLUMNS) :], cells[len(FIXED_COLUMNS) :], strict=True)
    )
    try:
        layer = Layer(layer_cell)
    except ValueError as error:
        raise ProbeError(
            f"no layer {layer_cell!r} in {line!r}; is the table still aligned?"
        ) from error
    return Row(input_cell, layer, type_cell, value_cell, extra)


def parse_rows(text: str) -> list[Row]:
    nonblank = [line for line in text.splitlines() if line.strip()]
    if not nonblank:
        return []
    header_line, *lines = nonblank
    header = header_line.split()
    if tuple(header[: len(FIXED_COLUMNS)]) != FIXED_COLUMNS:
        raise ProbeError(f"not a probe table: {header_line!r}")
    starts = _column_starts(header_line)
    bounds = list(zip(starts, [*starts[1:], None], strict=True))
    return [_row(line, bounds, header) for line in lines]
