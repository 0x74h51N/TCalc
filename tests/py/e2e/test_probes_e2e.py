#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The probe tools on the real binding. The values are placeholders: the tools hold no case."""

from __future__ import annotations

import argparse
import math
import subprocess
import sys
from dataclasses import dataclass, fields
from enum import Enum
from pathlib import Path

import calc_native
import pytest
from flint import acb, arb, ctx, fmpq
from probes.__main__ import main
from probes.cli import COMMANDS, Command, CommandName
from probes.editor import EditorStep, KeypadStep, NavKey, NavStep, TextStep, parse_step
from probes.flint_ref import (
    DEFAULT_DIGITS,
    GradeStatus,
    double_of,
    eval_flint,
    finite_decimal_of,
    format_ref,
)
from probes.grade import compare, grade_rows, infer_got_type, measure_value, ulps
from probes.layers import layer_rows
from probes.options import (
    OPTION_SPECS,
    READS_CASES,
    OptionKey,
    Options,
    WindowSize,
    add_arguments,
    options_from,
    parse_window_size,
    read_inputs,
)
from probes.ref_cmd import ref_rows
from probes.rows import (
    Column,
    ExtraCell,
    Layer,
    ProbeError,
    Row,
    ValueType,
    exact_text,
    format_rows,
    operand_input,
    parse_rows,
    value_text,
)
from probes.src_select import (
    EXIT_USAGE,
    SrcError,
    apply_src,
    extract_src,
    has_help_flag,
    strip_src,
    validate_src,
)
from probes.testcase import TestRow, beside, collect, field
from pytest import param

from tcalc.core.ops import Operation
from tcalc.core.utils import CalcValue

RAD = calc_native.AngleUnit.RAD
DEG = calc_native.AngleUnit.DEG
GRAD = calc_native.AngleUnit.GRAD
SHORT_DIGITS = 30
LOW_DIGITS = 10
UI_RENDER_COMMANDS = frozenset({CommandName.EDITOR, CommandName.RENDER, CommandName.PAINT})
LATEX_MACRO_MARKERS = ("\\root", "\\frac", "\\sqrt")
IN_RAD = (ExtraCell(Column.UNIT, RAD.name),)
BIG = calc_native.BigReal("0.5")
BIG_CX = calc_native.BigComplex(calc_native.BigReal("0.5"), calc_native.BigReal("2"))


@dataclass(frozen=True)
class TextCase:
    value: CalcValue
    value_text: str
    exact_text: str
    id: str


# one row per scalar arm of tcalc::Value
TEXT_CASES = [
    TextCase(3, "3", "3", "int"),
    TextCase(0.5, "0.5", (0.5).hex(), "float"),
    TextCase(1.5 - 0.5j, "(1.5-0.5j)", f"{(1.5).hex()},{(-0.5).hex()}", "complex"),
    TextCase(calc_native.Rational(-1, 2), "-1/2", "-1/2", "Rational"),
    TextCase(BIG, calc_native.decimal_text(BIG, 0), calc_native.decimal_text(BIG, 0), "BigReal"),
    TextCase(
        BIG_CX,
        calc_native.decimal_text(BIG_CX, 0),
        calc_native.decimal_text(BIG_CX, 0),
        "BigComplex",
    ),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in TEXT_CASES])
def test_value_text(case: TextCase) -> None:
    assert value_text(case.value) == case.value_text


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in TEXT_CASES])
def test_exact_text(case: TextCase) -> None:
    assert exact_text(case.value) == case.exact_text


def test_value_text_collection() -> None:
    items = calc_native.evaluate(
        calc_native.tokenize_string("[0.1, 1]"), calc_native.Calculator(), RAD
    )
    assert value_text(items) == "[0.1, 1.0]"


def test_operand_input() -> None:
    operands: list[CalcValue] = [2.0, 3, calc_native.Rational(1, 2), BIG]
    expected = f"+ dbl:{(2.0).hex()} int:3 rat:1/2 big:{calc_native.decimal_text(BIG, 0)}"
    assert operand_input("+", operands) == expected


def test_scalar_rejects_bool() -> None:
    with pytest.raises(TypeError, match="bool"):
        exact_text(True)


def test_help(capsys: pytest.CaptureFixture[str]) -> None:
    with pytest.raises(SystemExit) as exit_info:
        main(["--help"])
    out = capsys.readouterr().out
    assert exit_info.value.code == 0
    assert "ASCII aliases" in out
    assert "pow=^" not in out


@pytest.mark.parametrize(
    "argv",
    [
        param(["eval", "--help", "--src", "/nonexistent"], id="help-before-bad-src"),
        param(["--src", "/nonexistent", "eval", "--help"], id="bad-src-before-command-help"),
    ],
)
def test_help_skips_bad_src(argv: list[str], capsys: pytest.CaptureFixture[str]) -> None:
    with pytest.raises(SystemExit) as exit_info:
        main(argv)
    assert exit_info.value.code == 0
    assert "usage: scripts/probe eval" in capsys.readouterr().out


def test_src_followed_by_help_reports_missing_arg(capsys: pytest.CaptureFixture[str]) -> None:
    with pytest.raises(SystemExit) as exit_info:
        main(["eval", "--src", "-h"])
    assert exit_info.value.code == EXIT_USAGE
    assert "expected one argument" in capsys.readouterr().err


@pytest.mark.parametrize(
    "argv",
    [
        param(["ref", "fmpq(1, 3)", "--dig", "5"], id="ref-abbreviated-digits"),
        param(["eval", "1/3", "--on", "eval"], id="eval-abbreviated-only"),
    ],
)
def test_cli_rejects_abbreviated_flags(argv: list[str], capsys: pytest.CaptureFixture[str]) -> None:
    with pytest.raises(SystemExit) as exit_info:
        main(argv)
    assert exit_info.value.code == EXIT_USAGE
    assert "unrecognized arguments" in capsys.readouterr().err


@pytest.mark.parametrize(
    "command",
    [param(c, id=c.name) for c in COMMANDS if c.name not in UI_RENDER_COMMANDS],
)
def test_non_ui_command_example_is_flat(command: Command) -> None:
    assert not any(marker in command.example for marker in LATEX_MACRO_MARKERS)


@dataclass(frozen=True)
class DoubleCase:
    ball: acb | fmpq
    expected: float | complex | None
    id: str


DOUBLE_CASES = [
    DoubleCase(acb(fmpq(1, 2)), 0.5, "exact half"),
    DoubleCase(fmpq(1, 3), 1 / 3, "exact fmpq fraction"),
    DoubleCase(acb(arb(1, 1e-10)), None, "too wide for one double"),
    DoubleCase(acb(fmpq(1, 2), fmpq(-1, 4)), 0.5 - 0.25j, "complex"),
    DoubleCase(acb(0, fmpq(1, 2)), 0.5j, "imaginary"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in DOUBLE_CASES])
def test_double_of(case: DoubleCase) -> None:
    assert double_of(case.ball) == case.expected


def test_flint_ref_huge_fmpq_and_bounded_decimal() -> None:
    huge = eval_flint("fmpq(10**400)", RAD, SHORT_DIGITS)
    formatted = format_ref(huge, SHORT_DIGITS)
    assert len(formatted) < 50
    assert "e+400" in formatted
    with ctx.workdps(DEFAULT_DIGITS):
        assert finite_decimal_of("1.3e+155657055180967490") is not None
        assert finite_decimal_of("1.3e+9999999999999999999") is not None
        assert finite_decimal_of("inf") is None
        for bad in ("abc", "++inf", "--nan", "[1 +/- 0.1]", "1 +/- 0.1"):
            with pytest.raises(ValueError):
                finite_decimal_of(bad)


def test_options_schema_and_lazy_flint_import(pytestconfig: pytest.Config) -> None:
    assert {f.name for f in fields(Options)} == {str(key) for key in OPTION_SPECS} == set(OptionKey)
    proc = subprocess.run(
        [
            sys.executable,
            "-c",
            "import sys, probes.cli, probes.options, probes.layers, probes.vs; "
            "assert 'flint' not in sys.modules",
        ],
        env={
            "PYTHONPATH": f"{pytestconfig.rootpath / 'src'}:{pytestconfig.rootpath / 'scripts'}",
        },
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0, proc.stderr


def test_flint_ref_angle_reduction_and_types() -> None:
    assert format_ref(eval_flint("sin(360 * 10**40 + 30)", DEG, SHORT_DIGITS), SHORT_DIGITS) == (
        "0.500000000000000000000000000000"
    )
    assert format_ref(eval_flint("sin(100)", GRAD, SHORT_DIGITS), SHORT_DIGITS) == (
        "1.00000000000000000000000000000"
    )
    assert format_ref(eval_flint("polar(90)", DEG, SHORT_DIGITS), SHORT_DIGITS) == (
        "1.00000000000000000000000000000j"
    )
    assert format_ref(eval_flint("Fraction(1, 3)", RAD, SHORT_DIGITS), SHORT_DIGITS) == "1/3"
    assert format_ref(eval_flint("Decimal('0.5')", RAD, SHORT_DIGITS), SHORT_DIGITS) == (
        "0.500000000000000000000000000000"
    )
    with pytest.raises(ProbeError, match="unknown name"):
        eval_flint("foo + 1", RAD, SHORT_DIGITS)
    with pytest.raises(ProbeError, match="not callable"):
        eval_flint("pi(1)", RAD, SHORT_DIGITS)
    with pytest.raises(ProbeError, match="keyword arguments"):
        eval_flint("fmpq(p=1)", RAD, SHORT_DIGITS)
    with pytest.raises(ProbeError):
        eval_flint("True", RAD, SHORT_DIGITS)
    with pytest.raises(ProbeError, match="private attribute"):
        eval_flint("(1).__class__", RAD, SHORT_DIGITS)


def test_flint_only_big_grade_catches_boost_residual() -> None:
    third = calc_native.apply(
        calc_native.Calculator(),
        calc_native.OpId.Div,
        [calc_native.BigReal("1"), calc_native.BigReal("3")],
        RAD,
    )
    assert isinstance(third, calc_native.BigReal)
    text = calc_native.decimal_text(third, 0)
    for digits in (DEFAULT_DIGITS, 100):
        grade = measure_value(ValueType.BIG_REAL, text, fmpq(1, 3), digits)
        assert grade.error.startswith("residual ")
        assert not grade.error.startswith("residual 0 ")
        assert " 0e-" not in grade.error
        assert grade.abs_error is not None
        assert float(grade.abs_error) < 1e-70


def test_review_numeric_edge_cases() -> None:
    assert ulps(math.inf, math.inf) is None
    assert ulps(-math.inf, -math.inf) is None
    # B1: never print bogus 0e... on low-accuracy or zero-straddling balls
    g_tenth = measure_value(ValueType.BIG_REAL, "0.1", fmpq(1, 10), DEFAULT_DIGITS)
    assert " 0e-" not in g_tenth.error
    wide = eval_flint("sin(exp(300))", RAD, DEFAULT_DIGITS)
    assert " 0e+" not in measure_value(ValueType.FLOAT, "1.5", wide, DEFAULT_DIGITS).error
    assert " 0e+" not in measure_value(ValueType.BIG_REAL, "1.5", wide, DEFAULT_DIGITS).error
    cx_ref = eval_flint("1 + (sqrt(2)**2 - 2) * i", RAD, DEFAULT_DIGITS)
    assert " 0e-" not in measure_value(ValueType.BIG_COMPLEX, "2+0i", cx_ref, DEFAULT_DIGITS).error
    # B2: int/Rational inside wide ball must not grade as exact
    assert measure_value(ValueType.INT, "0", wide, DEFAULT_DIGITS).error == (
        GradeStatus.REFERENCE_TOO_WIDE
    )
    assert measure_value(ValueType.RATIONAL, "1/2", wide, DEFAULT_DIGITS).error == (
        GradeStatus.REFERENCE_TOO_WIDE
    )
    # B3 & B4: non-finite got or want always grades as NOT_FINITE
    big_exp = eval_flint("exp(1000)", RAD, SHORT_DIGITS)
    assert measure_value(ValueType.FLOAT, "inf", big_exp, SHORT_DIGITS).error == (
        GradeStatus.NOT_FINITE
    )
    assert measure_value(ValueType.FLOAT, "nan", wide, DEFAULT_DIGITS).error == (
        GradeStatus.NOT_FINITE
    )
    low_exp = eval_flint("exp(70)", RAD, LOW_DIGITS)
    assert measure_value(ValueType.FLOAT, "inf", low_exp, LOW_DIGITS).error == (
        GradeStatus.NOT_FINITE
    )
    # B5: component-wise zero reference on complex got uses off by, not ~4e18 ulp
    cx_err = measure_value(ValueType.COMPLEX, "1+1e-16j", fmpq(1), DEFAULT_DIGITS)
    assert cx_err.error == "0 ulp, off by 1.00e-16"
    assert cx_err.ulps is None


@dataclass(frozen=True)
class MeasureCase:
    type_label: str
    value_text: str
    expected_expr: str
    error: str
    id: str


MEASURE_CASES = [
    MeasureCase("CalculatorError", "Math error", "fmpq(1, 3)", GradeStatus.NOT_GRADED, "error row"),
    MeasureCase(ValueType.FLOAT, "1.0", "fmpq(10**400)", GradeStatus.NOT_FINITE, "huge fmpq"),
    MeasureCase(ValueType.FLOAT, "1.0", "ln(0)", GradeStatus.NOT_FINITE, "non-finite ball float"),
    MeasureCase(
        ValueType.BIG_REAL, "1.0", "ln(0)", GradeStatus.NOT_FINITE, "non-finite ball BigReal"
    ),
    MeasureCase(
        ValueType.BIG_REAL, "inf", "fmpq(10**400)", GradeStatus.NOT_FINITE, "non-finite BigReal val"
    ),
    MeasureCase(
        ValueType.BIG_REAL,
        "0.5",
        "sin(exp(300))",
        GradeStatus.REFERENCE_TOO_WIDE,
        "BigReal against too-wide reference",
    ),
    MeasureCase(
        ValueType.BIG_REAL,
        "1.0",
        "sqrt(-1)",
        "residual 1.00 - 1.00j rel 1.00, 1.00",
        "BigReal against complex reference",
    ),
    MeasureCase(ValueType.BIG_REAL, "0", "0", "residual 0 rel 0", "BigReal exact zero"),
    MeasureCase(ValueType.BIG_COMPLEX, "0+0i", "0", "residual 0 rel 0", "BigComplex exact zero"),
    MeasureCase(ValueType.FLOAT, "-2.0", "-2", "0 ulp", "double against exact int"),
    MeasureCase(
        ValueType.FLOAT,
        repr(1.2246467991473532e-16),
        "0",
        "off by 1.22e-16",
        "nonzero double against exact zero",
    ),
    MeasureCase(
        ValueType.FLOAT,
        repr(4.440892098500626e-16),
        "sqrt(2)**2 - 2",
        "off by 4.44e-16",
        "near-zero ball exposes real error",
    ),
    MeasureCase(ValueType.RATIONAL, "2", "2", GradeStatus.EXACT, "exact against exact"),
    MeasureCase(ValueType.BIG_INT, str(2**64), "fmpz(2)**64", GradeStatus.EXACT, "BigInt exact"),
    MeasureCase(
        ValueType.RATIONAL, "2", "log10(2) * 0 + 2", GradeStatus.EXACT, "exact against ball"
    ),
    MeasureCase(
        ValueType.BIG_COMPLEX,
        "1e+20+i",
        "10**20 + i",
        "residual 0 rel 0, 0",
        "BigComplex unit imag",
    ),
    MeasureCase(
        ValueType.BIG_COMPLEX,
        "1e+20-i",
        "10**20 - i",
        "residual 0 rel 0, 0",
        "BigComplex minus unit imag",
    ),
    MeasureCase(ValueType.BIG_COMPLEX, "i", "i", "residual 0 rel 0", "BigComplex i alone"),
    MeasureCase(ValueType.BIG_COMPLEX, "-i", "-i", "residual 0 rel 0", "BigComplex -i alone"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in MEASURE_CASES])
def test_measure_value(case: MeasureCase) -> None:
    reference = eval_flint(case.expected_expr, RAD, DEFAULT_DIGITS)
    assert measure_value(case.type_label, case.value_text, reference, DEFAULT_DIGITS).error == (
        case.error
    )


@pytest.mark.parametrize(
    ("raw", "expected"),
    [
        param("dbl:0.5", (ValueType.FLOAT, "0.5"), id="prefix-dbl"),
        param("big:0.5", (ValueType.BIG_REAL, "0.5"), id="prefix-big"),
        param("cx:0.5,-0.25", (ValueType.COMPLEX, "0.5,-0.25"), id="prefix-cx"),
        param("bigcx:1+i", (ValueType.BIG_COMPLEX, "1+i"), id="prefix-bigcx"),
        param("rat:1/3", (ValueType.RATIONAL, "1/3"), id="prefix-rat"),
        param("int:42", (ValueType.INT, "42"), id="prefix-int"),
        param("bigint:42", (ValueType.BIG_INT, "42"), id="prefix-bigint"),
        param("0.26185950714291484", (ValueType.FLOAT, "0.26185950714291484"), id="bare-float"),
        param("-0x1.8p+0", (ValueType.FLOAT, "-0x1.8p+0"), id="bare-signed-hex"),
        param(
            "0.33333333333333333333", (ValueType.BIG_REAL, "0.33333333333333333333"), id="bare-big"
        ),
        param("1e-400", (ValueType.BIG_REAL, "1e-400"), id="bare-underflow-big"),
        param("1/3", (ValueType.RATIONAL, "1/3"), id="bare-rational"),
        param("-7", (ValueType.INT, "-7"), id="bare-int"),
        param("1+2j", (ValueType.COMPLEX, "1+2j"), id="bare-complex"),
        param("1e+20+i", (ValueType.BIG_COMPLEX, "1e+20+i"), id="bare-bigcomplex"),
        param("inf", (ValueType.FLOAT, "inf"), id="bare-inf"),
    ],
)
def test_infer_got_type(raw: str, expected: tuple[ValueType, str]) -> None:
    assert infer_got_type(raw) == expected


@pytest.mark.parametrize(
    "raw",
    [
        param("", id="empty"),
        param("list:[1,2]", id="unsupported-list-prefix"),
        param("bogus:1", id="unknown-prefix"),
        param("big:abc", id="bad-bigreal-value"),
        param("int:1/2", id="bad-int-value"),
        param("rat:1/0", id="zero-denom-rational"),
    ],
)
def test_got_invalid_rejected(raw: str) -> None:
    with pytest.raises(ProbeError):
        got_type, got_text = infer_got_type(raw)
        measure_value(got_type, got_text, fmpq(1, 3), DEFAULT_DIGITS)


GOLDEN = "tests/py/e2e/test_eval_e2e.py::test_native_eval_golden[precedence-mul-over-add]"
ROOTS = "tests/py/e2e/test_eval_e2e.py::test_root_correctly_rounded"


def test_collect_one_row() -> None:
    (row,) = collect(GOLDEN, None)
    assert row.params["expr"] == "1+2*3"
    assert row.params["expected_value"] == 7.0


def test_collect_keyword_rows_of_dataclass_cases() -> None:
    rows = collect(ROOTS, "root-cube")
    assert rows
    assert all(type(row.params["case"]).__name__ == "RootCase" for row in rows)


def test_collect_nothing() -> None:
    with pytest.raises(ProbeError, match="no parametrized case"):
        collect("tests/py/e2e/test_eval_e2e.py::nope", None)


def test_collect_rejects_flag_target() -> None:
    with pytest.raises(ProbeError, match="must not start with '-'"):
        collect("-k", None)


def _options(*argv: str) -> Options:
    """Options as the command line gives them."""
    parser = argparse.ArgumentParser(allow_abbrev=False)
    add_arguments(parser, READS_CASES)
    return options_from(parser.parse_args(argv))


def test_read_inputs_from_a_test() -> None:
    options = _options("--test", GOLDEN, "--field", "expr")
    (one,) = read_inputs(options)
    assert one.text == "1+2*3"
    assert ExtraCell("test.expected_value", "7.0") in one.beside


def test_beside_nested_dataclass_and_private_attr() -> None:
    @dataclass(frozen=True)
    class Inner:
        expr: str
        expected: int

    @dataclass(frozen=True)
    class Outer:
        inner: Inner
        note: str

    row = TestRow("suite::case", {"outer": Outer(Inner("1+1", 2), "ok")})
    assert beside(row, "outer.inner.expr") == (ExtraCell("test.outer.inner.expected", "2"),)
    with pytest.raises(ProbeError, match="private attribute"):
        field(row, "outer.__class__")


def test_test_without_field_lists_rows(capsys: pytest.CaptureFixture[str]) -> None:
    assert main(["eval", "--test", GOLDEN]) == 0
    assert "expr=" in capsys.readouterr().out


def test_definitions_reach_the_inputs() -> None:
    options = _options("@A+@AB", "--def", "A=1", "--def", "AB=2")
    assert [one.text for one in read_inputs(options)] == ["(1)+(2)"]


def test_def_overrides_defs_file(tmp_path: Path) -> None:
    defs_file = tmp_path / "defs.txt"
    defs_file.write_text("M=10\nN=20\n", encoding="utf-8")
    options = _options("@M+@N", "--defs", str(defs_file), "--def", "M=99")
    assert [one.text for one in read_inputs(options)] == ["(99)+(20)"]


@pytest.mark.parametrize(
    "argv",
    [
        param((), id="empty-inputs"),
        param(("--", "@B"), id="undefined-def"),
        param(("--", "@+1"), id="nameless-marker"),
        param(("@M", "--def", "M="), id="empty-def-expr"),
        param(("1+1", "--test", GOLDEN, "--field", "expr"), id="test-with-positional"),
        param(("1+1", "-k", "foo"), id="orphan-keyword"),
        param(("1+1", "--field", "expr"), id="orphan-field"),
        param(("-", "-"), id="duplicate-stdin"),
    ],
)
def test_read_inputs_rejects_invalid_options(argv: tuple[str, ...]) -> None:
    options = _options(*argv)
    with pytest.raises(ProbeError):
        read_inputs(options)


def test_rows_read_back() -> None:
    rows = [
        Row("1/2", Layer.EVAL, ValueType.RATIONAL, "1/2", (ExtraCell("note", "a"),)),
        Row("2+2", Layer.APPLY, ValueType.INT, "4"),
    ]
    assert parse_rows(format_rows(rows)) == [
        rows[0],
        Row("2+2", Layer.APPLY, ValueType.INT, "4", (ExtraCell("note", ""),)),
    ]
    updated = rows[0].with_extra(ExtraCell("note", "b"))
    assert updated.extra_value("note") == "b"


def _table(path: Path, value: str) -> str:
    path.write_text(format_rows([Row("sqrt(2)", Layer.EVAL, ValueType.FLOAT, value, IN_RAD)]))
    return str(path)


def test_grade_single_table_requires_expected(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    table = _table(tmp_path / "one", repr(math.sqrt(2)))
    assert main(["grade", table]) == EXIT_USAGE
    assert "--expected" in capsys.readouterr().err


def test_grade_single_table_with_expected(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    table = _table(tmp_path / "one", repr(math.sqrt(2)))
    assert main(["grade", table, "--expected", "sqrt(2)"]) == 0
    (row,) = parse_rows(capsys.readouterr().out)
    assert row.extra_value(Column.ERROR) == "0 ulp"


def test_grade_compares_two_runs_with_and_without_expected(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    worse = repr(math.nextafter(math.sqrt(2), 2.0))
    old, new = _table(tmp_path / "old", worse), _table(tmp_path / "new", repr(math.sqrt(2)))
    assert main(["grade", old, new]) == 0
    plain_diff = capsys.readouterr().out
    assert "same 0 changed 1 unpaired 0" in plain_diff
    assert "changed  sqrt(2)  eval" in plain_diff

    assert main(["grade", old, new, "--expected", "sqrt(2)"]) == 0
    graded_diff = capsys.readouterr().out
    assert "better 1 worse 0" in graded_diff
    assert "better  sqrt(2)  eval" in graded_diff


def test_compare_all_layers_handles_error_flips_and_repeated_non_value_layers() -> None:
    old = [
        Row("1+1", Layer.EVAL, ValueType.INT, "2", IN_RAD),
        Row("2", Layer.ROUND_TRIP, ValueType.STR, "same"),
        Row("2*1", Layer.EVAL, ValueType.INT, "2", IN_RAD),
        Row("2", Layer.ROUND_TRIP, ValueType.STR, "same"),
        Row("1/0", Layer.EVAL, "CalculatorError", "Division by zero", IN_RAD),
    ]
    new = [
        Row("1+1", Layer.EVAL, ValueType.INT, "2", IN_RAD),
        Row("2", Layer.ROUND_TRIP, ValueType.STR, "same"),
        Row("2*1", Layer.EVAL, ValueType.FLOAT, "2.0", IN_RAD),
        Row("2", Layer.ROUND_TRIP, ValueType.STR, "int 2"),
        Row("1/0", Layer.EVAL, ValueType.FLOAT, "inf", IN_RAD),
    ]
    diff = compare(old, new)
    assert "same 2 changed 3 unpaired 0" in diff
    assert "changed  2*1  eval  int 2 -> float 2.0" in diff
    assert "changed  2  round trip  str same -> str int 2" in diff
    assert "changed  1/0  eval  CalculatorError Division by zero -> float inf" in diff


def test_grade_compares_bigreal_runs_with_expected(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    expr = "(1/3)*3.0000000000000000000000001"
    old_val = "1.000000000000000000000000033333333333333333333333333333333333333333333332"
    new_val = "1.000000000000000000000000033333333333333333333333333333333333333333333333"
    old_path, new_path = tmp_path / "old_big", tmp_path / "new_big"
    old_path.write_text(
        format_rows([Row(expr, Layer.BINDING, ValueType.BIG_REAL, old_val, IN_RAD)])
    )
    new_path.write_text(
        format_rows([Row(expr, Layer.BINDING, ValueType.BIG_REAL, new_val, IN_RAD)])
    )
    expected_expr = "fmpq(1, 3) * arb('3.0000000000000000000000001')"
    assert main(["grade", str(old_path), str(new_path), "--expected", expected_expr]) == 0
    assert "better 1 worse 0" in capsys.readouterr().out


def test_grade_rejects_a_repeated_value_input(tmp_path: Path) -> None:
    path = tmp_path / "twice"
    row = Row("sqrt(2)", Layer.EVAL, ValueType.FLOAT, "1.0", IN_RAD)
    path.write_text(format_rows([row, row]))
    assert main(["grade", str(path), str(path)]) == EXIT_USAGE


def test_grade_rows_preserves_non_value_rows() -> None:
    rows = [
        Row("1/3", Layer.EDITOR, ValueType.STR, "1 ÷ 3"),
        Row("1 ÷ 3", Layer.EVAL, ValueType.RATIONAL, "1/3", IN_RAD),
    ]
    graded = grade_rows(rows, "fmpq(1, 3)", RAD, DEFAULT_DIGITS)
    assert graded[0] == rows[0]
    assert graded[1].extra_value(Column.ERROR) == GradeStatus.EXACT


def test_field_names_a_missing_path() -> None:
    options = _options("--test", GOLDEN, "--field", "nope")
    with pytest.raises(ProbeError, match="nope.*expr"):
        read_inputs(options)


@dataclass(frozen=True)
class OpAloneCase:
    text: str
    input: str
    value: str
    id: str


OP_ALONE_CASES = [
    OpAloneCase("(2)⁻¹", "⁻¹ int:2", "1/2", "op"),
    OpAloneCase("\\root{8}{3}", "⌄ int:8 int:3", "2/1", "latex"),
    OpAloneCase("sqrt(4)", "√ int:4", "2/1", "call"),
    OpAloneCase("max(1,2,3)", "max list:[1,2,3]", "3", "variadic call"),
    OpAloneCase("-sin(π)", "u- rat:0/1", "0/1", "exact inner op"),
    OpAloneCase("A=2+1", "+ int:2 int:1", "3/1", "assignment"),
    OpAloneCase("log_{2}8", "log int:8 int:2", "3/1", "log with its base"),
    OpAloneCase("\\root{2}", "⌄ int:2 rat:2/1", "1.4142135623730951", "empty slot"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in OP_ALONE_CASES])
def test_layer_rows_op_alone(case: OpAloneCase) -> None:
    rows = {row.layer: row for row in layer_rows(case.text, RAD)}
    assert (rows[Layer.APPLY].input, rows[Layer.APPLY].value) == (case.input, case.value)


def test_layer_rows_handles_malformed_input() -> None:
    rows = {row.layer: row for row in layer_rows("(", RAD)}
    assert rows[Layer.BINDING].type == calc_native.CalculatorError.__name__


def test_layer_rows_shows_paren_split() -> None:
    rows = {row.layer: row for row in layer_rows(r"(\frac{1}{2},3)", RAD)}
    assert rows[Layer.SPLIT].value == "paren of 2 elements"


def test_layers_only_and_vs_cli(
    tmp_path: Path, pytestconfig: pytest.Config, capsys: pytest.CaptureFixture[str]
) -> None:
    assert main(["layers", "(8)⌄(3)", "--only", "binding"]) == 0
    rows = parse_rows(capsys.readouterr().out)
    assert [(r.layer, r.value) for r in rows] == [(Layer.BINDING, "2/1")]

    assert main(["layers", "(8)⌄(3)", "--vs", str(tmp_path / "--src-missing")]) == EXIT_USAGE
    err = capsys.readouterr().err
    assert "--vs is not a directory" in err
    assert "--src-missing" in err

    # B6: distinct expressions sharing identical Layer.APPLY operands compare cleanly
    assert (
        main(
            [
                "layers",
                "(8)⌄(3)",
                "8 root 3",
                "--vs",
                str(pytestconfig.rootpath / "src"),
            ]
        )
        == 0
    )
    out = capsys.readouterr().out
    assert "changed 0 unpaired 0" in out


@pytest.mark.parametrize(
    ("raw", "expected"),
    [
        param("left", NavStep("left", NavKey.LEFT), id="nav"),
        param("key:DIV", KeypadStep("key:DIV", Operation.DIV), id="keypad"),
        param("text:7", TextStep("text:7", "7"), id="text"),
    ],
)
def test_parse_step_valid(raw: str, expected: EditorStep) -> None:
    assert parse_step(raw) == expected


@pytest.mark.parametrize("raw", [param("key:NOPE", id="unknown-op"), param("bogus", id="unknown")])
def test_parse_step_invalid(raw: str) -> None:
    with pytest.raises(ProbeError):
        parse_step(raw)


def test_parse_window_size_valid() -> None:
    assert parse_window_size("800x600") == WindowSize(800, 600)


@pytest.mark.parametrize(
    "raw",
    [
        param("0x600", id="zero-width"),
        param("800x0", id="zero-height"),
        param("²x³", id="non-ascii-digits"),
        param("800", id="missing-separator"),
    ],
)
def test_parse_window_size_invalid(raw: str) -> None:
    with pytest.raises(ProbeError):
        parse_window_size(raw)


@dataclass(frozen=True)
class RefCase:
    text: str
    unit: calc_native.AngleUnit
    digits: int
    expected_type: ValueType
    expected_value: str
    expected_double: str
    id: str


REF_CASES = [
    RefCase(
        "fmpq(1, 3)", RAD, DEFAULT_DIGITS, ValueType.FMPQ, "1/3", "0.3333333333333333", "exact"
    ),
    RefCase(
        "fmpq(1, 3)",
        RAD,
        LOW_DIGITS,
        ValueType.FMPQ,
        "1/3",
        "0.3333333333333333",
        "exact-low-digits",
    ),
    RefCase(
        "exp(70)",
        RAD,
        SHORT_DIGITS,
        ValueType.ACB,
        "2.51543867091916700626578117425e+30",
        "2.515438670919167e+30",
        "irrational-real",
    ),
    RefCase(
        "exp(70)",
        RAD,
        LOW_DIGITS,
        ValueType.ACB,
        "2.515438671e+30",
        GradeStatus.NO_SINGLE_DOUBLE,
        "low-digits-no-single-double",
    ),
    RefCase(
        "exp(1000)",
        RAD,
        SHORT_DIGITS,
        ValueType.ACB,
        "1.97007111401704699388887935224e+434",
        GradeStatus.NOT_FINITE,
        "overflow-double",
    ),
    RefCase(
        "exp(i)",
        RAD,
        SHORT_DIGITS,
        ValueType.ACB,
        "0.540302305868139717400936607443 + 0.841470984807896506652502321630j",
        "(0.5403023058681398+0.8414709848078965j)",
        "complex-acb",
    ),
    RefCase(
        "sin(30)",
        DEG,
        SHORT_DIGITS,
        ValueType.ACB,
        "0.500000000000000000000000000000",
        "0.5",
        "deg-angle-unit",
    ),
    RefCase(
        "atanh(10**400 + i)",
        RAD,
        SHORT_DIGITS,
        ValueType.STR,
        GradeStatus.REFERENCE_TOO_WIDE,
        "",
        "cancelled-ball-too-wide",
    ),
    RefCase("ln(0)", RAD, SHORT_DIGITS, ValueType.STR, GradeStatus.NOT_FINITE, "", "log-zero"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in REF_CASES])
def test_ref_rows(case: RefCase) -> None:
    expected = Row(
        case.text,
        Layer.REF,
        case.expected_type,
        case.expected_value,
        (ExtraCell(Column.UNIT, case.unit.name), ExtraCell(Column.DOUBLE, case.expected_double)),
    )
    assert ref_rows(case.text, case.unit, case.digits) == [expected]


def test_ref_zero_ball_resolves_positive_zero_double_at_high_digits() -> None:
    (row,) = ref_rows("sin(pi)", RAD, 350)
    assert (row.type, row.extra_value(Column.DOUBLE)) == (ValueType.ACB, "0.0")


def test_ref_got_on_normal_and_wide_zero_status_rows(capsys: pytest.CaptureFixture[str]) -> None:
    assert main(["ref", "ln(fmpq(4, 3)) / ln(3)", "--got", "0.26185950714291484"]) == 0
    (row,) = parse_rows(capsys.readouterr().out)
    assert (row.extra_value(Column.GOT), row.extra_value(Column.ERROR)) == (
        "0.26185950714291484",
        "1 ulp",
    )

    assert main(["ref", "sqrt(2)**2 - 2", "--got", repr(4.440892098500626e-16)]) == 0
    (wide_row,) = parse_rows(capsys.readouterr().out)
    assert wide_row.extra_value(Column.ERROR) == "off by 4.44e-16"

    assert main(["ref", "fmpq(1, 3)", "exp(2)", "--got", "0.333"]) == EXIT_USAGE
    assert "exactly one input" in capsys.readouterr().err


def test_ref_cli_batch(capsys: pytest.CaptureFixture[str]) -> None:
    code = main(
        ["ref", "fmpq(1, 3)", "unknown_sym + 1", "exp(2)", "--unit", "rad", "--digits", "30"]
    )
    rows = parse_rows(capsys.readouterr().out)
    assert (code, [(r.layer, r.extra_value(Column.DOUBLE)) for r in rows]) == (
        0,
        [
            (Layer.REF, "0.3333333333333333"),
            (Layer.PROBE, ""),
            (Layer.REF, "7.38905609893065"),
        ],
    )


class SrcSetup(Enum):
    EMPTY_STRING = "empty-string"
    MISSING = "missing"
    FILE = "file"
    EMPTY_DIR = "empty"
    WRONG_EXT = "wrong-ext"
    NATIVE_ONLY = "native-only"
    COMPLETE = "complete"


@dataclass(frozen=True)
class SrcCase:
    setup: SrcSetup
    error_match: str | None
    id: str


SRC_CASES = [
    SrcCase(SrcSetup.EMPTY_STRING, "empty", "empty-string"),
    SrcCase(SrcSetup.MISSING, "not a directory", "missing-dir"),
    SrcCase(SrcSetup.FILE, "not a directory", "file-not-dir"),
    SrcCase(SrcSetup.EMPTY_DIR, "no compatible calc_native module", "dir-without-native"),
    SrcCase(SrcSetup.WRONG_EXT, "no compatible calc_native module", "dir-with-wrong-abi"),
    SrcCase(SrcSetup.NATIVE_ONLY, "no tcalc package", "dir-without-tcalc"),
    SrcCase(SrcSetup.COMPLETE, None, "complete-src"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in SRC_CASES])
def test_validate_src(case: SrcCase, tmp_path: Path, pytestconfig: pytest.Config) -> None:
    if case.setup is SrcSetup.EMPTY_STRING:
        with pytest.raises(SrcError, match=case.error_match):
            validate_src("")
        return
    target = tmp_path / case.id
    if case.setup is SrcSetup.FILE:
        target.write_text("")
    elif case.setup is not SrcSetup.MISSING:
        target.mkdir()
        if case.setup is SrcSetup.WRONG_EXT:
            (target / "calc_native.cpython-000-bogus.so").write_text("")
        if case.setup in (SrcSetup.NATIVE_ONLY, SrcSetup.COMPLETE):
            native_so = next((pytestconfig.rootpath / "src").glob("calc_native*.so"))
            (target / native_so.name).symlink_to(native_so)
        if case.setup is SrcSetup.COMPLETE:
            (target / "tcalc").symlink_to(pytestconfig.rootpath / "src" / "tcalc")
    if case.error_match is not None:
        with pytest.raises(SrcError, match=case.error_match):
            validate_src(target)
    else:
        assert validate_src(target) == target.resolve()


@pytest.mark.parametrize(
    ("argv", "expected"),
    [
        param(["eval", "1/3"], None, id="absent"),
        param(["eval", "1/3", "--src", "/a/b"], "/a/b", id="separate-arg"),
        param(["--src", "/a/b", "eval", "1/3"], "/a/b", id="before-command"),
        param(["eval", "--src=/a/b", "1/3"], "/a/b", id="equals-arg"),
        param(["eval", "--src=", "1/3"], "", id="empty-equals-arg"),
        param(["eval", "--src", "/a", "--src", "/b"], "/b", id="last-wins"),
        param(["eval", "--", "--src", "/a"], None, id="after-double-dash"),
        param(["eval", "--src"], None, id="dangling-flag"),
    ],
)
def test_extract_src(argv: list[str], expected: str | None) -> None:
    assert extract_src(argv) == expected


def test_has_help_and_strip_src_edge_cases() -> None:
    assert has_help_flag(["eval", "--help"])
    assert not has_help_flag(["eval", "--", "--help"])
    assert strip_src(["--src", "/a", "eval", "1/3"]) == ["eval", "1/3"]
    assert strip_src(["eval", "--src", "-h"]) == ["eval", "--src", "-h"]
    assert strip_src(["eval", "--src", "--", "-1"]) == ["eval", "--src", "--", "-1"]
    assert extract_src(["eval", "--src", "--", "-1"]) is None
    assert extract_src(["eval", "--src", "-h"]) is None


def test_apply_src_rejects_already_loaded(tmp_path: Path, pytestconfig: pytest.Config) -> None:
    alt_src = tmp_path / "alt_src"
    alt_src.mkdir()
    native_so = next((pytestconfig.rootpath / "src").glob("calc_native*.so"))
    (alt_src / native_so.name).symlink_to(native_so)
    (alt_src / "tcalc").symlink_to(pytestconfig.rootpath / "src" / "tcalc")
    with pytest.raises(SrcError, match="cannot override already-loaded"):
        apply_src(["ref", "fmpq(1, 3)", "--src", str(alt_src)], pytestconfig.rootpath / "src")


@dataclass(frozen=True)
class CliSrcCase:
    complete: bool
    before_command: bool
    expected_code: int
    expected_substr: str
    id: str


CLI_SRC_CASES = [
    CliSrcCase(False, False, EXIT_USAGE, "no compatible calc_native module", "rejects-incomplete"),
    CliSrcCase(True, False, 0, "1/3", "runs-complete-after-command"),
    CliSrcCase(True, True, 0, "1/3", "runs-complete-before-command"),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in CLI_SRC_CASES])
def test_probe_cli_src_flag(case: CliSrcCase, tmp_path: Path, pytestconfig: pytest.Config) -> None:
    alt_src = tmp_path / "alt_src"
    alt_src.mkdir()
    sentinel = tmp_path / "loaded_alt_tcalc"
    if case.complete:
        native_so = next((pytestconfig.rootpath / "src").glob("calc_native*.so"))
        (alt_src / native_so.name).symlink_to(native_so)
        alt_pkg = alt_src / "tcalc"
        alt_pkg.mkdir()
        for entry in (pytestconfig.rootpath / "src" / "tcalc").iterdir():
            if entry.name not in ("__init__.py", "__pycache__"):
                (alt_pkg / entry.name).symlink_to(entry)
        (alt_pkg / "__init__.py").write_text(
            f"from pathlib import Path\nPath({str(sentinel)!r}).write_text('ok')\n",
            encoding="utf-8",
        )
    argv = (
        ["--src", str(alt_src), "layers", "1/3", "--only", "binding"]
        if case.before_command
        else ["layers", "1/3", "--only", "binding", "--src", str(alt_src)]
    )
    proc = subprocess.run(
        [str(pytestconfig.rootpath / "scripts/probe"), *argv],
        capture_output=True,
        text=True,
        check=False,
    )
    stream = proc.stdout if case.expected_code == 0 else proc.stderr
    assert (proc.returncode, case.expected_substr in stream, sentinel.exists()) == (
        case.expected_code,
        True,
        case.complete,
    )
