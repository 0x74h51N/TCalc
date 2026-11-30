#
#
#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#

from __future__ import annotations

import pytest

pytest.importorskip("calc_native")
import calc_native

param = pytest.param


def _eval(expr: str) -> object:
    from tcalc.core.native_eval import evaluate_branch
    from tcalc.core.parser import tokenize

    calc_native.clear_vars()
    return evaluate_branch(tokenize(expr), calc_native.Calculator(), calc_native.AngleUnit.RAD)


@pytest.mark.parametrize(
    ("expr", "expected_type", "expected_value"),
    [
        # ----------------------------
        # mean — scalar arms
        # ----------------------------
        param("mean[1,2,3,4]", "float", 2.5, id="mean-int-even-to-double"),
        param("mean[1,2,3]", "float", 2.0, id="mean-int-odd-to-double"),
        param("mean[1.5, 2.5]", "float", 2.0, id="mean-double"),
        # ----------------------------
        # unary-op auto-inserts "(": the arg paren must be transparent grouping,
        # so "mean([..])" == "mean[..]" (the inner List passes through unchanged).
        # ----------------------------
        param("mean([1,2,3,4,5,6])", "float", 3.5, id="mean-paren-wrapped-list"),
        param("min([3,1,2])", "float", 1.0, id="min-paren-wrapped-list"),
        param("median([1,2,3,4])", "float", 2.5, id="median-paren-wrapped-list"),
        param("mean[1e400, 3e400]", "BigReal", "e+400", id="mean-bigreal-arm"),
        param("mean[1+2j, 3+4j]", "complex", (2.0, 3.0), id="mean-complex-arm"),
        # ----------------------------
        # mean — List of Points → centroid
        # ----------------------------
        param("mean[(0,0),(2,4)]", "Point", (1.0, 2.0), id="mean-centroid"),
        # ----------------------------
        # mean — result chains into other ops (plain CalcValue)
        # ----------------------------
        param("mean[1,2,3]+10", "float", 12.0, id="mean-chains-add"),
        param("2*mean[2,4,6]", "float", 8.0, id="mean-chains-mul"),
        param("sqrt(mean[16,16])", "float", 4.0, id="mean-chains-into-sqrt"),
        # ----------------------------
        # min / max — keep the input arm, single scan
        # ----------------------------
        param("min[3,1,2]", "float", 1.0, id="min-int"),
        param("max[3,1,2]", "float", 3.0, id="max-int"),
        param("min[1.5, 0.5, 2.5]", "float", 0.5, id="min-double"),
        # ----------------------------
        # median — nth_element; odd keeps arm, even averages
        # ----------------------------
        param("median[5,1,4,2,3]", "float", 3.0, id="median-odd-shuffled"),
        param("median[1,2,3,4]", "float", 2.5, id="median-even-averages"),
        # ----------------------------
        # min / max — List of Points → bounding-box corners
        # ----------------------------
        param("min[(1,4),(3,2)]", "Point", (1.0, 2.0), id="min-bbox-low-corner"),
        param("max[(1,4),(3,2)]", "Point", (3.0, 4.0), id="max-bbox-high-corner"),
    ],
)
def test_reduction_eval_golden(expr: str, expected_type: str, expected_value: object) -> None:
    out = _eval(expr)

    if expected_type == "float":
        assert isinstance(out, (int, float))
        assert float(out) == pytest.approx(expected_value)
        return

    if expected_type == "complex":
        assert isinstance(out, complex)
        assert isinstance(expected_value, tuple)
        assert out.real == pytest.approx(expected_value[0])
        assert out.imag == pytest.approx(expected_value[1])
        return

    if expected_type == "Point":
        assert isinstance(out, calc_native.Collection)
        assert out.kind == calc_native.Collection.Kind.Point
        assert isinstance(expected_value, tuple)
        assert len(out) == len(expected_value)
        for actual, expected in zip(out, expected_value):
            assert actual == pytest.approx(expected)
        return

    # BigReal (and any stringly-checked arm): substring match on repr.
    assert type(out).__name__ == expected_type
    assert isinstance(expected_value, str)
    assert expected_value in str(out)


@pytest.mark.parametrize(
    ("expr", "expected_msg_substr"),
    [
        param("mean[]", "mean of an empty collection", id="mean-empty"),
        param("min[]", "min of an empty collection", id="min-empty"),
        param("min[1+2j, 3]", "min-max not defined for complex values", id="min-complex"),
        param("max[1+2j, 3]", "min-max not defined for complex values", id="max-complex"),
        param("median[1+2j, 3]", "median is not defined for complex values", id="median-complex"),
    ],
)
def test_reduction_eval_errors(expr: str, expected_msg_substr: str) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error) as exc_info:
        _eval(expr)
    assert expected_msg_substr in str(exc_info.value)


def test_call_token_evaluates_function():
    out = _eval("sin(45)")
    assert isinstance(out, (int, float))
    a = _eval("mean([1,2,3])")
    b = _eval("mean[1,2,3]")
    assert isinstance(a, (int, float)) and isinstance(b, (int, float))
    assert float(a) == pytest.approx(float(b)) == pytest.approx(2.0)


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("x̄(2,3,5,6)", 4.0, id="mean-bare-args"),
        param("x̄[2,3,5,6]", 4.0, id="mean-bracket"),
        param("x̄([2,3,5,6])", 4.0, id="mean-paren-wrapped-list"),
        param("x̄(2,3)", 2.5, id="mean-two-args"),
        param("gcd(12,8)", 4, id="gcd-two-args"),
        param("gcd(12,8,6)", 2, id="gcd-three-args"),
        param("gcd[12,8]", 4, id="gcd-bracket"),
        param("gcd([12,8])", 4, id="gcd-paren-wrapped-list"),
        param("lcm(4,6)", 12, id="lcm-two-args"),
    ],
)
def test_variadic_call_args(expr: str, expected: float) -> None:
    result = _eval(expr)
    assert isinstance(result, (int, float))
    assert result == float(expected)


@pytest.mark.parametrize(
    ("expr", "expected_msg_substr"),
    [
        param("x̄((3,4))", "single point", id="mean-of-point"),
        param("sin(45,2)", "takes 1 argument", id="too-many-args"),
        param("sin([2,3])", "not defined for a list or point", id="scalar-fn-collection"),
        param("gcd(21, 3/9)", "only defined for integers", id="gcd-non-integer"),
        param("lcm(4, 2.5)", "only defined for integers", id="lcm-non-integer"),
        param(
            "gcd(10^{60}+1/2,3)", "only defined for integers", id="gcd-bigreal-fraction-past-snap"
        ),
        param(
            "gcd((3^{40}+12)/3^{39},6)",
            "only defined for integers",
            id="gcd-bigreal-just-over-integer",
        ),
        param(
            "gcd(3^{40}/(3^{39}+12),6)",
            "only defined for integers",
            id="gcd-bigreal-just-under-integer",
        ),
        param("gcd(10^{19}+1/2,3)", "only defined for integers", id="gcd-bigreal-half-past-int64"),
        param(
            "gcd(2^{265}+1,3)", "needs multiprecision mode", id="gcd-rounded-bigreal-past-72-digits"
        ),
        param("gcd(10^{80}+1,3)", "needs multiprecision mode", id="gcd-bigreal-past-72-digits"),
        param(
            "gcd(10^{400000},10^{399999})",
            "needs multiprecision mode",
            id="gcd-power-token-past-bit-bound",
        ),
        param("gcd(1000000!,3)", "needs multiprecision mode", id="gcd-factorial-token-huge"),
        param("gcd(2000!,3)", "needs multiprecision mode", id="gcd-factorial-token-past-bit-bound"),
        param("gcd(2^{3},[6,10])", "List of List not allowed", id="gcd-power-token-beside-list"),
        param(
            "gcd(2^{9223372036854775807},0)",
            "needs multiprecision mode",
            id="gcd-power-past-bit-bound-beside-zero",
        ),
        param(
            "gcd(2^{9223372036854775807},4^{9223372036854775807})",
            "needs multiprecision mode",
            id="gcd-powers-past-bit-bound-alone",
        ),
        param("gcd(2.5^{1000},2)", "only defined for integers", id="gcd-power-fraction-base"),
        param("gcd(10^{400.5},2)", "only defined for integers", id="gcd-power-irrational-root"),
        param("gcd(200.5!,2)", "only defined for integers", id="gcd-factorial-fraction"),
        param(
            "gcd(2.5^{1000},[1,2])", "List of List not allowed", id="gcd-fraction-power-then-list"
        ),
        param("gcd(2^{3},)", "empty element", id="gcd-power-token-beside-empty"),
        param("gcd(2^{-100},2)", "only defined for integers", id="gcd-power-negative-exponent"),
        param("gcd((-3)!,2)", "Math error", id="gcd-factorial-negative"),
        param(
            "gcd(2^{265},1/2)", "only defined for integers", id="gcd-power-token-beside-fraction"
        ),
        param("gcd(2^{265},i)", "only defined for integers", id="gcd-power-token-beside-complex"),
        param("lcm(2^{16384},3)", "needs multiprecision mode", id="lcm-past-bit-bound"),
        param(
            "gcd(2^{9223372036854775807})",
            "needs multiprecision mode",
            id="gcd-power-past-bit-bound-alone",
        ),
        param(
            "lcm(2^{9223372036854775807})",
            "needs multiprecision mode",
            id="lcm-power-past-bit-bound-alone",
        ),
        param(
            "lcm(2^{9223372036854775807},1)",
            "needs multiprecision mode",
            id="lcm-power-past-bit-bound-beside-one",
        ),
        param(
            "gcd(0,0,2^{9223372036854775807})",
            "needs multiprecision mode",
            id="gcd-power-past-bit-bound-beside-zeros",
        ),
        param(
            "lcm(2^{16000},3^{10000},1.5)",
            "only defined for integers",
            id="lcm-fraction-after-step-past-bound",
        ),
        param("gcd(2^{3},1/2,[1,2])", "List of List not allowed", id="gcd-power-token-list-first"),
        param(
            "lcm(2^{9223372036854775807},3)",
            "needs multiprecision mode",
            id="lcm-power-token-infinite",
        ),
    ],
)
def test_call_arg_errors(expr: str, expected_msg_substr: str) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error) as exc_info:
        _eval(expr)
    assert expected_msg_substr in str(exc_info.value)


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("mod(7,3)", 1, id="mod"),
        param("intdiv(7,2)", 3, id="intdiv"),
        param("nCr(5,2)", 10, id="ncr"),
        param("nPr(5,2)", 20, id="npr"),
        param("nCr(3^{40}/3^{39},2)", 3, id="ncr-bigreal-exact-quotient"),
        param("nPr(3^{40}/3^{39},2)", 6, id="npr-bigreal-exact-quotient"),
        param("nCr((1/3)^{40}*3^{41},2)", 3, id="ncr-bigreal-noise-under-integer"),
        param("nCr((3^{60})^{1/60},2)", 3, id="ncr-bigreal-root-power"),
        param("nPr(\\sqrt{3^{42}}/3^{20},2)", 6, id="npr-bigreal-sqrt-noise"),
    ],
)
def test_fixed_arity_calls(expr: str, expected: int) -> None:
    result = _eval(expr)
    if isinstance(result, (int, float)):
        assert float(result) == pytest.approx(float(expected))
    else:
        assert str(result) == str(expected)


@pytest.mark.parametrize(
    ("expr", "expected_msg_substr"),
    [
        param("mod(7)", "mod takes 2 arguments", id="too-few"),
        param("mod(7,3,1)", "mod takes 2 arguments", id="too-many"),
        param("nCr([1,2],3)", "is not defined for a list or point", id="collection-arg"),
        param("sin(90,3)", "sin takes 1 argument", id="unary-arity-still-1"),
        param("mod 5", "mod must be written as mod(...)", id="bare-no-parens"),
        param("4 mod 3", "mod must be written as mod(...)", id="bare-infix"),
        param("4 nCr 3", "nCr must be written as nCr(...)", id="bare-infix-ncr"),
        param(
            "nCr(3^{40}/(3^{39}-12),2)",
            "choose is only defined for integers",
            id="ncr-bigreal-near-integer",
        ),
        param(
            "nCr(-10^{19},2)", "choose is only defined for integers", id="ncr-bigreal-under-int64"
        ),
    ],
)
def test_fixed_arity_errors(expr: str, expected_msg_substr: str) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error) as exc_info:
        _eval(expr)
    assert expected_msg_substr in str(exc_info.value)
