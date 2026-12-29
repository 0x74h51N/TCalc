#
#
#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#

from __future__ import annotations

import math
import os
from dataclasses import dataclass
from decimal import MAX_EMAX, MAX_PREC, MIN_EMIN, Context, Decimal, localcontext

import pytest

pytest.importorskip("calc_native")
import calc_native

from tests.py.helpers import editor_canonical

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
os.environ.setdefault("QT_LOGGING_RULES", "*=false")

param = pytest.param


# raw -> canonical round-trips for the current test; conftest dumps this only when
# the test fails, so a failing eval shows exactly where the round-trip landed.
CANON_LOG: list[tuple[str, str]] = []


def _canonicalize(expr: str) -> str:
    canonical = editor_canonical(expr)
    CANON_LOG.append((expr, canonical))
    return canonical


def _eval(expr: str) -> object:
    from tcalc.core.native_eval import evaluate_branch
    from tcalc.core.parser import tokenize

    calc_native.clear_vars()
    return evaluate_branch(
        tokenize(_canonicalize(expr)), calc_native.Calculator(), calc_native.AngleUnit.RAD
    )


@pytest.mark.parametrize(
    ("expr", "expected_type", "expected_value"),
    [
        # ----------------------------
        # precedence / associativity
        # ----------------------------
        param("1+2*3", "float", 7.0, id="precedence-mul-over-add"),
        param("(1+2)*3", "float", 9.0, id="paren-overrides-precedence"),
        param("2^{3^{2}}", "float", 512.0, id="pow-right-assoc"),
        param("(2^3)^2", "float", 64.0, id="pow-parens-left-group"),
        param("-2^2", "float", -4.0, id="unary-vs-pow"),
        param("(-2)^2", "float", 4.0, id="pow-negative-base"),
        param("1/2/3", "float", (1.0 / 2.0) / 3.0, id="left-assoc-division-chain"),
        param("1/(2/3)", "float", 1.5, id="paren-changes-division-assoc"),
        # ----------------------------
        # unary / sign folding (edge, not repeats)
        # ----------------------------
        param("-(2+3)", "float", -5.0, id="unary-negate"),
        param("1+--+2", "float", 3.0, id="mixed-sign-collapse-plus"),
        param("1+-+--+--++--+2", "float", -1.0, id="insane-sign-collapse"),
        # ----------------------------
        # nesting + stack discipline
        # ----------------------------
        param("(1+(2*(3+(4*5))))", "float", 47.0, id="deep-nesting"),
        param("1/(2+3*4)", "float", 1.0 / 14.0, id="div-with-precedence"),
        # ----------------------------
        # implicit multiplication
        # ----------------------------
        param("10e + 0", "float", 27.18281828459045, id="implicit-mul-constant"),
        param(
            "1e1610e + 0", "BigReal", "2.718281828459045e+1610", id="implicit-mul-constant-bigreal"
        ),
        param("(1e-3 + 2e-3) * 1000", "float", 3.0, id="scientific-notation-flow"),
        param("2π", "float", 2.0 * math.pi, id="pi-symbol-implicit-mul"),
        param("π*10^309", "BigReal", "3.141592653589793e+309", id="pi-symbol-promotes-bigreal"),
        # ----------------------------
        # named constants (constant table)
        # ----------------------------
        param("pi", "float", math.pi, id="const-pi"),
        param("π", "float", math.pi, id="const-pi-symbol"),
        param("e", "float", math.e, id="const-e"),
        param("φ", "float", 1.618033988749895, id="const-phi"),
        param("τ", "float", 2.0 * math.pi, id="const-tau"),
        param("i", "complex", (0.0, 1.0), id="const-imaginary-unit"),
        # constants inside normal operations
        param("pi+e", "float", math.pi + math.e, id="const-sum"),
        param("i^2", "complex", (-1.0, 0.0), id="const-i-squared"),
        param("2τ", "float", 4.0 * math.pi, id="const-tau-implicit-mul"),
        param("c", "float", 299792458.0, id="const-c"),
        param("ℏ", "float", 6.62607015e-34 / (2 * math.pi), id="const-hbar"),
        param("2c", "float", 2 * 299792458.0, id="const-c-implicit-mul"),
        param("2(3+4)", "float", 14.0, id="implicit-mul-paren"),
        param("2sqrt(9)", "float", 6.0, id="implicit-mul-func"),
        param("(1+1)(1+2)", "float", 6.0, id="implicit-mul-paren-paren"),
        param("2(-3+4)", "float", 2.0, id="implicit-mul-paren-with-unary"),
        # ----------------------------
        # postfix percent
        # ----------------------------
        param("50%", "float", 0.5, id="postfix-percent"),
        param("200*3%", "float", 6.0, id="percent-postfix-after-mul"),
        param("50%+50%", "float", 1.0, id="percent-sum"),
        param("(1+1)%*200", "float", 4.0, id="percent-after-paren-then-mul"),
        param("3%*200", "float", 6.0, id="percent-then-mul"),
        # ----------------------------
        # function domain -> complex promotion
        # ----------------------------
        param("sqrt(4)", "float", 2.0, id="sqrt-positive"),
        param("sqrt(-1)", "complex", (0.0, 1.0), id="sqrt-domain-promotes-complex"),
        param("sqrt(-1)^2", "complex", (-1.0, 0.0), id="complex-pow-collapses-to-real"),
        param("sqrt(-1)*sqrt(-1)", "complex", (-1.0, 0.0), id="complex-mul-collapses-to-real"),
        param("log(-1)", "complex", (0.0, 1.364376353841841), id="log-domain-promotes-complex"),
        param("ln(-1)", "complex", (0.0, math.pi), id="ln-domain-promotes-complex"),
        # ----------------------------
        # root operator domain behavior
        # ----------------------------
        param("(-4) ⌄ 2", "complex", (0.0, 2.0), id="root-domain-complex"),
        param("-4 ⌄ 2", "float", -2.0, id="root-noncomplex-with-leading-minus"),
        param("sqrt(-1)*sqrt(-4)", "complex", (-2.0, 0.0), id="complex-mul-imaginary-units"),
        param(
            "log(-1) + log(-2)",
            "complex",
            (0.3010299956639812, 2.728752707683683),
            id="complex-add-two-domains",
        ),
        param("sqrt(-1) / sqrt(-4)", "complex", (0.5, 0.0), id="complex-div-imaginary-units"),
        param("(sqrt(-1))^2", "complex", (-1.0, 0.0), id="imaginary-unit-squared"),
        param("sqrt(-1)^4", "complex", (1.0, 0.0), id="imaginary-unit-fourth-power"),
        param("ln(-e)", "complex", (1.0, math.pi), id="ln-negative-e-exact"),
        param("sqrt(-2)*sqrt(-2)", "complex", (-2.0, 0.0), id="complex-mul-same-base"),
        # ----------------------------
        # BigReal promotion + non-overflow path
        # ----------------------------
        param("2^309", "BigInt", str(2**309), id="pow-large-exp-exact"),
        param("10^308", "BigInt", "1" + "0" * 308, id="pow-ten-308-promotes"),
        param(
            "1.7976931348623157e308^2",
            "BigInt",
            "323170060713109998320439596646649" + "0" * 584,
            id="pow-dblmax-digits-squared-exact",
        ),
        param("14^308", "BigInt", str(14**308), id="pow-overflow-promotes-bigint"),
        param("10^(-400)", "BigReal", "e-400", id="pow-underflow-promotes-bigreal"),
        param("10^309", "BigInt", "1" + "0" * 309, id="pow-promotes-bigint"),
        param("10^{23}", "BigInt", "1" + "0" * 23, id="pow-ten-23-exact"),
        param("10^{200}", "BigInt", "1" + "0" * 200, id="pow-ten-200-exact"),
        param("10^{200}*10^{200}", "BigInt", "1" + "0" * 400, id="pow-ten-200-squared-exact"),
        param("10^{19}", "BigInt", "1" + "0" * 19, id="pow-ten-19-exact"),
        param("3^{40}", "BigInt", "12157665459056928801", id="pow-three-40-exact"),
        param("(1/3)^{-40}", "BigReal", "1.215766545905693e+19", id="pow-third-neg-40-exact"),
        param("intdiv(1e19,1)", "BigInt", "1" + "0" * 19, id="intdiv-past-i64-widens"),
        param("intdiv(1e300,1)", "BigInt", "1" + "0" * 300, id="intdiv-huge-widens"),
        param(
            "intdiv(9223372036854775807,1)",
            "int",
            "9223372036854775807",
            id="intdiv-i64-max-stays-int",
        ),
        param(
            "intdiv(1000000000000000000,1000000000000000000)",
            "int",
            "1",
            id="intdiv-large-operands-quotient-one",
        ),
        param(
            "intdiv(4611686018427387904,3)",
            "int",
            "1537228672809129301",
            id="intdiv-large-quotient-exact-int",
        ),
        param(
            "intdiv(1152921504606846976,7)",
            "int",
            "164703072086692425",
            id="intdiv-large-quotient-by-seven",
        ),
        param(
            "intdiv(-9223372036854775807,-1)",
            "int",
            "9223372036854775807",
            id="intdiv-negative-by-minus-one",
        ),
        param(
            "intdiv(-9223372036854775807,2)",
            "int",
            "-4611686018427387903",
            id="intdiv-large-negative-truncates",
        ),
        param(
            "intdiv(9223372036854775807,1099511627776)",
            "int",
            "8388607",
            id="intdiv-large-operand-small-quotient",
        ),
        param(
            "intdiv(9007199254740993,1)",
            "int",
            "9007199254740993",
            id="intdiv-past-bound-stays-int",
        ),
        param("intdiv(7/2,1/3)", "int", "10", id="intdiv-of-fractions"),
        param("0!", "int", "1", id="factorial-zero"),
        param("5!", "int", "120", id="factorial-is-an-integer"),
        param("18!-6402373705728000", "float", 0.0, id="factorial-18-diff"),
        param("19!-121645100408832000", "float", 0.0, id="factorial-19-diff"),
        param("Γ(19)-6402373705728000", "float", 0.0, id="gamma-19-diff"),
        param(
            "intdiv(-9223372036854775807-1,-1)",
            "BigInt",
            "9223372036854775808",
            id="intdiv-i64-min-by-minus-one-widens",
        ),
        param(
            "atan(intdiv(1000000000000000000,1000000000000000000))",
            "float",
            0.7853981633974483,
            id="atan-of-intdiv",
        ),
        param("intdiv(1e19,3)", "int", "3333333333333333333", id="intdiv-past-i64-third"),
        param("intdiv(7,2)", "int", "3", id="intdiv-small-stays-int"),
        param("intdiv(-7,2)", "int", "-3", id="intdiv-negative-truncates"),
        param(
            "intdiv(9007199254740991,1)",
            "int",
            "9007199254740991",
            id="intdiv-below-bound-stays-int",
        ),
        param("3037000500²", "BigInt", "9223372037000250000", id="sqr-past-i64-exact"),
        param("sqr(3037000500)", "BigInt", "9223372037000250000", id="sqr-call-past-i64-exact"),
        param("3486784401³", "BigInt", "42391158275216203514294433201", id="cube-past-i64-exact"),
        param("⏨19", "BigInt", "1" + "0" * 19, id="pow10-19-exact"),
        param("⏨23", "BigInt", "1" + "0" * 23, id="pow10-23-exact"),
        param("⏨30", "BigInt", "1" + "0" * 30, id="pow10-30-exact"),
        param("⏨(-23)", "BigReal", "1e-23", id="pow10-neg-23-exact"),
        param("10^{2.5}", "float", 316.22776601683796, id="pow-half-exp-ten-stays-double"),
        param("2^{0.5}", "float", 1.4142135623730951, id="pow-half-exp-stays-double"),
        param("2^(0.1)", "float", 1.0717734625362931, id="pow-decimal-exp-stays-double"),
        param("atan(2^(0.1))", "float", 0.8200278036585581, id="atan-of-fractional-power"),
        param("asin((1/3)^(1/2))", "float", 0.6154797086703873, id="asin-of-fractional-power"),
        param("acos(0.9^(1.5))", "float", 0.5475261377077443, id="acos-of-fractional-power"),
        param("sinh(1.05^(2.5))", "float", 1.3858438635844228, id="sinh-of-fractional-power"),
        param("cosh(2^(0.1))", "float", 1.6314775737232652, id="cosh-of-fractional-power"),
        param("tanh(3^(1/3))", "float", 0.8941496661860572, id="tanh-of-fractional-power"),
        param("asinh(2^(0.1))", "float", 0.9312255966719867, id="asinh-of-fractional-power"),
        param("acosh(2^(0.1))", "float", 0.3766455997542678, id="acosh-of-fractional-power"),
        param("atanh(0.5^(0.1))", "float", 1.6813227297368156, id="atanh-of-fractional-power"),
        param(
            "atan((-2)^(0.1))",
            "complex",
            (0.8218037832200523, 0.15931969729966955),
            id="atan-of-negative-base-fractional-power",
        ),
        param(
            "acosh((-2)^(0.1))",
            "complex",
            (0.6055675116158038, 0.5408543608076344),
            id="acosh-of-negative-base-fractional-power",
        ),
        # A BigReal runs the BigReal arm of these ops (#229). Expected: python-flint.
        param("atan(3^{40})", "BigReal", "1.57079632679489", id="atan-of-power-past-i64"),
        param("asin((1/3)^{40})", "BigReal", "8.22526333996995", id="asin-of-tiny-power"),
        param("acos((1/2)^{64})", "BigReal", "1.57079632679489", id="acos-of-tiny-power"),
        param("sinh(1/10^{19})", "BigReal", "1e-19", id="sinh-of-tiny-quotient"),
        param("cosh(1/10^{19})-1", "BigReal", "5e-39", id="cosh-of-tiny-quotient"),
        param(
            "asinh(9223372036854775807+1)",
            "BigReal",
            "44.3614195558365",
            id="asinh-of-sum-past-i64",
        ),
        param("acosh(10^{19})", "BigReal", "44.4422639474468", id="acosh-of-power-past-i64"),
        param(
            "atanh(1/(3037000500*3037000500))",
            "BigReal",
            "1.0842021724684",
            id="atanh-of-tiny-quotient",
        ),
        param("cbrt(3^{42})", "int", "4782969", id="cbrt-of-power-past-i64"),
        param("atan(intdiv(1e16,1))", "float", 1.5707963267948966, id="atan-of-wide-intdiv"),
        param(
            "atan(10000000000000000000)",
            "BigReal",
            "1.57079632679489",
            id="atan-of-bigreal-literal",
        ),
        param("atan(10^{400})", "BigReal", "1.57079632679489", id="atan-of-bigreal-past-double"),
        param("atan(1/10^{400})", "BigReal", "1e-400", id="atan-of-bigreal-below-double"),
        param("asin(1/10^{400})", "BigReal", "1e-400", id="asin-of-bigreal-below-double"),
        param("sinh(1/10^{400})", "BigReal", "1e-400", id="sinh-of-bigreal-below-double"),
        param("asinh(10^{400})", "BigReal", "921.727184378178", id="asinh-of-bigreal-past-double"),
        param("acosh(10^{400})", "BigReal", "921.727184378178", id="acosh-of-bigreal-past-double"),
        param("atanh(1/10^{400})", "BigReal", "1e-400", id="atanh-of-bigreal-below-double"),
        param("cbrt(10^{400})", "BigReal", "2.15443469003188", id="cbrt-of-bigreal-past-double"),
        param("cbrt(10^{60})", "BigInt", "100000000000000000000", id="cbrt-of-power-of-ten"),
        param("cbrt(-10^{400})", "BigReal", "-2.15443469003188", id="cbrt-of-negative-bigreal"),
        param("asinh(3^{40})", "BigReal", "44.6376387272843", id="asinh-keeps-bigreal-digits"),
        param(
            "asin((1/2)^{1030})",
            "BigReal",
            "8.69169475979375",
            id="asin-of-bigreal-subnormal-in-double",
        ),
        param(
            "asin((1/2)^{1100})",
            "BigReal",
            "7.36215182902286",
            id="asin-of-bigreal-far-below-double",
        ),
        param("asin(1-10^{-30})", "BigReal", "1.570796326794895", id="asin-just-inside-the-domain"),
        param(
            "acosh(1+10^{-30})", "BigReal", "1.41421356237309", id="acosh-just-inside-the-domain"
        ),
        # A double result that overflows reruns in the new BigReal arm.
        param("sinh(1000)", "BigReal", "9.85035557008523", id="sinh-overflows-into-bigreal"),
        param("cosh(1000)", "BigReal", "9.85035557008523", id="cosh-overflows-into-bigreal"),
        param(
            "∠(3^{40})", "BigComplex", "-0.793951545613101", id="polar-of-bigreal-keeps-its-digits"
        ),
        param("sqrt(10^309)", "BigReal", "e+154", id="bigreal-sqrt-does-not-overflow"),
        param("(10^307)/(10^306)", "int", "10", id="div-of-big-powers-narrows"),
        param("(10^309)/(10^308)", "int", "10", id="div-of-powers-past-double-narrows"),
        param("3^40", "BigInt", "12157665459056928801", id="pow-i64-overflow-value"),
        param("2^62", "int", "4611686018427387904", id="pow-i64-boundary-value"),
        param("(1/2)^(-62)", "BigReal", "4.611686018427388e+18", id="pow-neg-exp-boundary-value"),
        param("(3/2)^100", "BigReal", "4.065611775352152e+17", id="pow-frac-overflow-value"),
        param("0.0000000001 * 0.0000000001", "BigReal", "1e-20", id="rational-denominator-value"),
        param("1e16!", "BigReal", "e+155657055180967490", id="factorial-bigreal-huge"),
        param("1e17!", "BigReal", "inf", id="factorial-overflows-to-inf"),
        param("e^{10^{20}}", "BigReal", "inf", id="e-pow-overflows-to-inf"),
        param(
            "\\sum_{n=9223372036854775806}^{9223372036854775807} 2^{n}",
            "BigReal",
            "inf",
            id="closed-geometric-two-infinite-powers",
        ),
        param(
            "\\sum_{n=9223372036854775806}^{9223372036854775807} (-2)^{n}",
            "BigReal",
            "-inf",
            id="closed-geometric-infinite-powers-of-two-signs",
        ),
        param(
            "\\sum_{n=-9223372036854775807}^{-9223372036854775806} (1/2)^{n}",
            "BigReal",
            "inf",
            id="closed-geometric-infinite-powers-of-a-fraction",
        ),
        param(
            "\\sum_{n=9223372036854775806}^{9223372036854775807} -3*2^{n}",
            "BigReal",
            "-inf",
            id="closed-geometric-infinite-powers-below-zero",
        ),
        param("10^309 + e", "BigReal", "e+309", id="bigreal-promotes-e"),
        # A whole literal is the integer it writes (#352), so its mod is exact.
        param("mod(93e0,3)", "Rational", "0", id="mod-exact-division-of-scientific-integer"),
        param("mod(93e0,31)", "Rational", "0", id="mod-exact-division-large-divisor"),
        param("mod(92e0,3)", "Rational", "2", id="mod-remainder-of-scientific-integer"),
        # A close paren typed before its open one is skipped: the infix trig reads only its operand.
        param("sin 2 )", "float", 0.9092974268256817, id="infix-sin-before-stray-close-paren"),
        param(
            "∠ 2 )",
            "complex",
            (-0.4161468365471424, 0.9092974268256817),
            id="infix-polar-before-stray-close-paren",
        ),
        # fmod of two doubles is exact in the subnormal band too: a rerun would read other numbers.
        param("mod(1e0,1e-308)", "float", 3.198766609527795e-309, id="mod-subnormal-stays-float"),
        param("ln(1)", "float", 0.0, id="ln-one-stays-float"),
        param("ln(2)-ln(2)", "float", 0.0, id="equal-transcendentals-stay-float"),
        # ----------------------------
        # BigReal + complex -> BigComplex promotion
        # ----------------------------
        param(
            "10^309 + sqrt(-1)",
            "BigComplex",
            "e+309",
            id="bigreal-plus-complex-promotes-bigcomplex",
        ),
        param(
            "sqrt(-1) + 10^309",
            "BigComplex",
            "e+309",
            id="complex-plus-bigreal-promotes-bigcomplex",
        ),
        # ----------------------------
        # a BigReal outside the real domain -> BigComplex
        # ----------------------------
        param("sqrt(-1e400)", "BigComplex", "0+1e+200i", id="sqrt-huge-negative-bigreal"),
        # The upper side of the cut, pinned by the imaginary part's sign (#229).
        param(
            "asin(10^{400})", "BigComplex", "+921.72718437817", id="asin-of-bigreal-past-the-domain"
        ),
        param(
            "acos(10^{400})",
            "BigComplex",
            "0-921.72718437817",
            id="acos-of-bigreal-past-the-domain",
        ),
        param(
            "acosh(-10^{400})",
            "BigComplex",
            "+3.1415926535897",
            id="acosh-of-bigreal-past-the-domain",
        ),
        param(
            "atanh(10^{400})",
            "BigComplex",
            "+1.5707963267948",
            id="atanh-of-bigreal-past-the-domain",
        ),
        param(
            "asin(10^{400}+0i)",
            "BigComplex",
            "+921.72718437817",
            id="asin-of-bigcomplex-on-the-cut",
        ),
        param(
            "sinh(1000+i)",
            "BigComplex",
            "+8.2887884022675",
            id="sinh-of-complex-overflows-into-bigcomplex",
        ),
        # Off the cut, where Boost's textbook formulas cancel.
        param(
            "asin(10^{20}+i)", "BigComplex", "+46.744849040440", id="asin-of-bigcomplex-large-real"
        ),
        param(
            "asin(10^{30}+i)", "BigComplex", "+69.770699970381", id="asin-of-bigcomplex-larger-real"
        ),
        param(
            "asinh(-10^{400}+i)",
            "BigComplex",
            "-921.72718437817",
            id="asinh-of-bigcomplex-negative-real",
        ),
        param("tanh(10^{20}+i)", "BigComplex", "1+0i", id="tanh-of-bigcomplex-large-real"),
        param("√(-1e400)", "BigComplex", "0+1e+200i", id="sqrt-sign-huge-negative-bigreal"),
        param("sqrt(-1e-400)", "BigComplex", "0+1e-200i", id="sqrt-tiny-negative-bigreal"),
        param(
            "sqrt(-2e308)",
            "BigComplex",
            "0+1.414213562373095e+154i",
            id="sqrt-just-past-double-negative",
        ),
        param("(-1e400)⌄2", "BigComplex", "0+1e+200i", id="root-degree-two-huge-negative"),
        param(r"\root{-10^{400}}{}", "BigComplex", "0+1e+200i", id="root-no-degree-huge-negative"),
        param("(-4e400)⌄4", "BigComplex", "1e+100+1e+100i", id="root-degree-four-huge-negative"),
        param("(-4e400)⌄(-2)", "BigComplex", "0-5e-201i", id="root-negative-degree-huge-negative"),
        param("(-4e400)⌄0.5", "BigInt", "16" + "0" * 800, id="root-half-degree-huge-negative"),
        param("(-1e400)⌄2.5", "BigInt", "1" + "0" * 160, id="root-fractional-degree-huge-negative"),
        param(
            "ln(-1e400)",
            "BigComplex",
            "921.0340371976183+3.141592653589793i",
            id="ln-huge-negative-bigreal",
        ),
        param(
            "log(-1e400)", "BigComplex", "400+1.364376353841841i", id="log-huge-negative-bigreal"
        ),
        param(
            "log_{2}(-10^{400})",
            "BigComplex",
            "1328.771237954945+4.532360141827194i",
            id="log-base-two-huge-negative-bigreal",
        ),
        param(
            "(-8e399)⌄3", "BigInt", "-2" + "0" * 133, id="root-odd-degree-huge-negative-stays-real"
        ),
        param(
            "(-1e400)⌄(1/3)", "BigInt", "-1" + "0" * 1200, id="root-reciprocal-degree-huge-negative"
        ),
        param(
            "(1e400)⌄(1/3)", "BigInt", "1" + "0" * 1200, id="root-reciprocal-degree-huge-positive"
        ),
        param(
            "(-π)⌄(1/3)", "float", -31.006276680299816, id="root-reciprocal-degree-negative-double"
        ),
        # The reciprocal of int64 min (#249). The float and complex checks are approximate, so
        # the digits a double drops below 1e-16 in the roots near 1 are #231's.
        param(
            "(-9223372036854775807-1)^(-1)",
            "BigReal",
            "-1.084202172485504e-19",
            id="pow-minus-one-recip-i64-min",
        ),
        param(
            "(-9223372036854775807-1)⁻¹",
            "float",
            -1.0842021724855044e-19,
            id="recip-recip-i64-min",
        ),
        param(
            "((-9223372036854775807-1)/3)⁻¹",
            "float",
            -3.2526065174565133e-19,
            id="recip-of-third-recip-i64-min",
        ),
        param("(1)⌄(-9223372036854775807-1)", "float", 1.0, id="root-of-one-recip-i64-min"),
        param(
            "(-1)⌄(-9223372036854775807-1)",
            "complex",
            (1.0, -3.4061215800865546e-19),
            id="root-of-minus-one-recip-i64-min",
        ),
        param(
            "(0.5)⌄(-9223372036854775807-1)",
            "float",
            1.000000000000000000075151,
            id="root-of-half-recip-i64-min",
        ),
        param(
            "(1/3)⌄(-9223372036854775807-1)",
            "float",
            1.000000000000000000119112,
            id="root-of-third-recip-i64-min",
        ),
        param(
            "(9223372036854775807)⌄(-9223372036854775807-1)",
            "float",
            0.9999999999999999952654764,
            id="root-of-i64-max-recip-i64-min",
        ),
        param(
            "(-9223372036854775807-1)⌄(-1)",
            "float",
            -1.0842021724855044e-19,
            id="root-degree-minus-one-recip-i64-min",
        ),
        param(
            "(-9223372036854775807-1)⌄(-9223372036854775807-1)",
            "complex",
            (0.9999999999999999952654764, -3.4061215800865546e-19),
            id="root-of-itself-recip-i64-min",
        ),
        param(
            "(-9223372036854775807-1)^(-1/3)",
            "Rational",
            "-1/2097152",
            id="pow-minus-third-recip-i64-min",
        ),
        param(
            "((-9223372036854775807-1)/3)⌄(-8)",
            "complex",
            (0.0045148599892078299, -0.0018701162397455287),
            id="root-of-third-degree-minus-eight-recip-i64-min",
        ),
        param(
            "(8)⌄((-9223372036854775807-1)/3)",
            "float",
            0.9999999999999999993236395,
            id="root-degree-third-recip-i64-min",
        ),
        param(
            "(-8)⌄((-9223372036854775807-1)/3)",
            "complex",
            (0.9999999999999999993236395, -1.021836474025966376e-18),
            id="root-negative-degree-third-recip-i64-min",
        ),
        param(
            "\\root{-9223372036854775807-1}{-3}",
            "Rational",
            "-1/2097152",
            id="latex-root-degree-minus-three-i64-min",
        ),
        param(
            "\\root{1}{-9223372036854775807-1}", "float", 1.0, id="latex-root-of-one-degree-i64-min"
        ),
        param("(0.5)⌄(-9223372036854775807)", "float", 1.0, id="root-of-half-degree-minus-i64-max"),
        param(
            "\\root{0.5}{-9223372036854775807}",
            "float",
            1.0,
            id="latex-root-of-half-degree-minus-i64-max",
        ),
        param(
            "\\root{8}{(-9223372036854775807-1)/3}",
            "float",
            1.0,
            id="latex-root-degree-third-i64-min",
        ),
        param(
            "\\root{-9223372036854775807-1}{-1}",
            "float",
            -1.0842021724855044e-19,
            id="latex-root-degree-minus-one-i64-min",
        ),
        param(
            "(-9223372036854775807-1)^{\\frac{-1}{3}}",
            "Rational",
            "-1/2097152",
            id="pow-frac-minus-third-i64-min",
        ),
        param("ln(10^{-400})", "BigReal", "-921.0340371976183", id="ln-tiny-positive-stays-real"),
        param("sqrt(10^{-400})", "BigReal", "1e-200", id="sqrt-tiny-positive-stays-real"),
        # ----------------------------
        # an imaginary literal or a complex result past double's range -> BigComplex
        # ----------------------------
        param("1e400i", "BigComplex", "0+1e+400i", id="imaginary-literal-past-double"),
        param("i1e400", "BigComplex", "0+1e+400i", id="imaginary-constant-past-double"),
        param("1e-400i", "BigComplex", "0+1e-400i", id="imaginary-literal-underflow"),
        param("1e400i-1e400i", "BigComplex", "0+0i", id="imaginary-literal-past-double-cancels"),
        param(
            "(1e400i)^{2}", "BigComplex", "-1e+800+0i", id="imaginary-literal-past-double-squared"
        ),
        param("1e400+1e400i", "BigComplex", "1e+400+1e+400i", id="bigreal-plus-imaginary-literal"),
        # ----------------------------
        # a literal at the edge of BigReal's exponent range (#333)
        # ----------------------------
        param(
            "1e288230376151711744",
            "BigReal",
            "1e+288230376151711744",
            id="literal-at-bigreal-max-exponent",
        ),
        param(
            "1.5e-9999999999999999999999", "float", 0.0, id="dot-literal-exponent-past-int64-min"
        ),
        param("1.5e-9223372036854775808", "float", 0.0, id="dot-literal-exponent-int64-min"),
        param(
            "0.0e9999999999999999999999", "float", 0.0, id="zero-dot-literal-exponent-past-int64"
        ),
        param("1e200i*1e200i", "BigComplex", "-1e+400+0i", id="complex-mul-overflow"),
        param("1e-200i*1e-200i", "BigComplex", "-1e-400+0i", id="complex-mul-underflow"),
        param("(2i)^{2000}", "BigComplex", "1.148130695274255e+602+0i", id="complex-pow-overflow"),
        param(
            "exp(1000+i)",
            "BigComplex",
            "1.064433965627625e+434+1.657757680453514e+434i",
            id="complex-exp-overflow",
        ),
        # ----------------------------
        # a negative base under a root's exponent
        # ----------------------------
        param("(-4)^{0.5}", "complex", (0.0, 2.0), id="pow-negative-base-half"),
        param("(-4)^{-0.5}", "complex", (0.0, -0.5), id="pow-negative-base-minus-half"),
        param(
            "(-8)^{0.25}",
            "complex",
            (1.189207115002721, 1.189207115002721),
            id="pow-negative-base-quarter",
        ),
        param("(-2)^{1/3}", "float", -1.2599210498948732, id="pow-negative-base-third"),
        param(
            "(-2)^{0.3333333333333333}",
            "complex",
            (0.6299605249474367, 1.0911236359717213),
            id="pow-negative-base-decimal-third",
        ),
        param("(-2)^{2/3}", "float", 1.5874010519681995, id="pow-negative-base-two-thirds"),
        param(
            "(-10)^{1000/3}",
            "BigReal",
            "2.154434690031884e+333",
            id="pow-negative-base-odd-q-past-double",
        ),
        param(
            "(-10)^{1001/3}",
            "BigReal",
            "-4.641588833612779e+333",
            id="pow-negative-base-odd-q-odd-p-past-double",
        ),
        param(
            "(-1/3)^{2000/3}",
            "BigReal",
            "8.301632811185657e-319",
            id="pow-negative-fraction-odd-q-below-double",
        ),
        param("(-8)⌄3", "Rational", "-2", id="root-negative-base-cube"),
        param("\\root{-8}{3}", "Rational", "-2", id="latex-root-negative-base-cube"),
        param("(-8)^{\\frac{1}{3}}", "Rational", "-2", id="pow-frac-negative-base-third"),
        param("\\root{-2}{3}", "float", -1.2599210498948732, id="latex-root-negative-base-third"),
        param(
            "(-2)^{1.1}",
            "complex",
            (-2.0386342710747225, -0.66239242808759126),
            id="pow-negative-base-decimal-exponent",
        ),
        param(
            "(-2)^{11/10}",
            "complex",
            (-2.0386342710747225, -0.66239242808759126),
            id="pow-negative-base-eleven-tenths",
        ),
        param(
            "(-2)^{\\frac{11}{10}}",
            "complex",
            (-2.0386342710747225, -0.66239242808759126),
            id="pow-frac-negative-base-eleven-tenths",
        ),
        param(
            "(-2)^{1.0000000000001}",
            "complex",
            (-2.0000000000001386, -6.283185307180022e-13),
            id="pow-negative-base-near-one",
        ),
        # The rational root's power is past int64 only above this one (#263).
        param("8^{61/3}", "Rational", "2305843009213693952", id="pow-exact-root-inside-i64"),
        param("\\root{8}{3/61}", "Rational", "2305843009213693952", id="latex-root-inside-i64"),
        param(
            "(8)⌄(3/61)", "Rational", "2305843009213693952", id="root-fractional-degree-inside-i64"
        ),
        # An irrational root keeps the corrected double power, past int64 too.
        param("10^{100/3}", "float", 2.1544346900318836e33, id="pow-irrational-root-past-i64"),
        param(
            "\\root{10}{3/100}", "float", 2.1544346900318836e33, id="latex-root-irrational-past-i64"
        ),
        param(
            "(10)⌄(3/100)", "float", 2.1544346900318836e33, id="root-fractional-degree-irrational"
        ),
        param("(-10^{400})^{0.5}", "BigComplex", "0+1e+200i", id="pow-huge-negative-base-half"),
        param("(-4+0i)^{0.5}", "complex", (0.0, 2.0), id="pow-complex-negative-base-half"),
        # ----------------------------
        # Collection literals (List / Point)
        # ----------------------------
        param("[1, 2, 3]", "List", [1, 2, 3], id="list-bare-numbers"),
        param("[]", "List", [], id="list-empty"),
        param("(3, 4)", "Point", (3, 4), id="point-arity-2"),
        param("(1, 2, 3)", "Point", (1, 2, 3), id="point-arity-3"),
        param("[\\frac{1}{2}, 3]", "List", [0.5, 3.0], id="list-with-latex-element"),
        param("[1+2, 3*4]", "List", [3, 12], id="list-with-expression-element"),
        param("[1,2,3", "List", [1, 2, 3], id="list-unclosed"),
        param("[(1,2)]", "List", [(1, 2)], id="list-singleton-point-wrapped"),
        param("[(1,2),(3,4)]", "List", [(1, 2), (3, 4)], id="list-of-points"),
        # arity-1 "(...)" is transparent grouping: "(x)" == "x" for collections too.
        param("([1, 2])", "List", [1, 2], id="paren-groups-list"),
        param("((1, 2))", "Point", (1, 2), id="paren-groups-point"),
        # ----------------------------
        # Variable assignment returns value (single-expr, integer result)
        # ----------------------------
        param("A = 5", "float", 5.0, id="assign-integer-returns-value"),
        param("ᵉ", "float", 1.602176634e-19, id="const-elementary-charge"),
        param("mₑ", "float", 9.1093837139e-31, id="const-electron-mass"),
        param("k", "float", 1.380649e-23, id="const-boltzmann"),
        param("R", "float", 8.314462618, id="const-gas"),
        param("Nₐ", "float", 6.02214076e23, id="const-avogadro"),
        param("F", "float", 96485.33212, id="const-faraday"),
        param("σ_{SB}", "float", 5.670374419e-8, id="const-stefan-boltzmann"),
        param("b_{W}", "float", 2.897771955e-3, id="const-wien"),
        param("R_{K}", "float", 25812.80745, id="const-von-klitzing"),
        param("K_{J}", "float", 483597.8484e9, id="const-josephson"),
        param("μ_{B}", "float", 9.2740100657e-24, id="const-bohr-magneton"),
        param("μ_{N}", "float", 5.0507837393e-27, id="const-nuclear-magneton"),
        # ----------------------------
        # Collection arity-1 demote (scalar canonicalization)
        # ----------------------------
        param("[5]", "float", 5.0, id="list-arity-1-demote-scalar"),
        param("[2+3]", "float", 5.0, id="list-arity-1-demote-expression"),
        param("(2+3", "float", 5.0, id="paren-unclosed-grouping"),
        param("{2+3", "float", 5.0, id="brace-unclosed-grouping"),
        param("1+2)", "float", 3.0, id="stray-close-skipped"),
        param("[[5]]", "float", 5.0, id="nested-list-arity-1-demote-chain"),
        # ----------------------------
        # a base raised to its own logarithm cancels to the logarithm's argument, and the
        # argument comes back as itself: the exact type is the claim, since the numeric path
        # this replaces returned a float that was one ulp out (e^ln(56) = 56.000000000000014)
        # ----------------------------
        param("e^{ln(56)}", "int", "56", id="e-pow-ln-int"),
        param("e^{ln(80)}", "int", "80", id="e-pow-ln-int-80"),
        param("e^{ln(1000)}", "int", "1000", id="e-pow-ln-int-1000"),
        param("e^{ln 56}", "int", "56", id="e-pow-ln-infix"),
        param("e^{(ln(56))}", "int", "56", id="e-pow-ln-parenthesized"),
        param("e^{ln(e^{ln(7)})}", "int", "7", id="e-pow-ln-nested"),
        param("exp(ln(56))", "int", "56", id="exp-of-ln-int"),
        param("10^{log(56)}", "int", "56", id="ten-pow-log-int"),
        param("10^{log(1000)}", "int", "1000", id="ten-pow-log-int-1000"),
        # mod of exact operands (#262); a double operand keeps the double arm
        param("mod(1e-3,1/3)", "float", 0.001, id="mod-double-operand-stays-float"),
        param("mod(7/2,1/3)", "Rational", "1/6", id="mod-fraction"),
        param("mod(5/3,1/4)", "Rational", "1/6", id="mod-fraction-quarter"),
        param("mod(3.5,1/3)", "Rational", "1/6", id="mod-decimal-dividend"),
        param("mod(1/3,0.1)", "Rational", "1/30", id="mod-decimal-divisor"),
        param("mod(-7/2,1/3)", "Rational", "-1/6", id="mod-negative-dividend"),
        param("mod(7/2,-1/3)", "Rational", "1/6", id="mod-negative-divisor"),
        param("mod(-7/2,-1/3)", "Rational", "-1/6", id="mod-negative-both"),
        param("mod(3,1/2)", "Rational", "0", id="mod-exact-zero"),
        param("mod(2^{5},1e1)", "Rational", "2", id="mod-small-power-by-integer-literal"),
        param("mod(2^{5},100e-1)", "float", 2.0, id="mod-small-power-by-double"),
        param("mod(-(2^{-1}),3)", "Rational", "-1/2", id="mod-negated-power-value"),
        param("mod(0,1/3)", "Rational", "0", id="mod-zero-dividend"),
        param("mod(9223372036854775807,1/2)", "Rational", "0", id="mod-quotient-past-i64"),
        param("mod(10^{18}+1/3,7)", "Rational", "4/3", id="mod-fraction-past-2-53"),
        param("mod(9223372036854775807/2,1/3)", "Rational", "1/6", id="mod-large-fraction"),
        param("mod(9007199254740993,2)", "Rational", "1", id="mod-integer-past-2-53"),
        param("mod(1000000000000000001,7)", "Rational", "2", id="mod-integer-past-2-53-by-7"),
        param("mod(-7,3)", "Rational", "-1", id="mod-negative-integer"),
        param("mod(1/3,7/2)", "Rational", "1/3", id="mod-divisor-over-dividend"),
        param("exp(ln(1/2))", "Rational", "1/2", id="exp-of-ln-fraction"),
        param("e^{ln(2.5)}", "Rational", "5/2", id="e-pow-ln-decimal"),
        param("e^{ln(-1)}", "Rational", "-1", id="e-pow-ln-negative"),
        param("10^{log(-5)}", "Rational", "-5", id="ten-pow-log-negative"),
        param("e^{ln(10^{400})}", "BigInt", "1" + "0" * 400, id="e-pow-ln-bigint"),
        param("e^{ln(10^{-400})}", "BigReal", "1e-400", id="e-pow-ln-bigreal-small"),
        param("e^{ln(10^{400}i)}", "BigComplex", "0+1e+400i", id="e-pow-ln-bigcomplex"),
        # ----------------------------
        # a logarithm that carries its base
        # ----------------------------
        param("log_{2}8", "Rational", "3", id="log-base-two-exact"),
        param("log_{3}243", "Rational", "5", id="log-base-three-exact"),
        param("log_{2}(1/8)", "Rational", "-3", id="log-base-two-fraction"),
        param("log_{1/2}8", "Rational", "-3", id="log-fractional-base"),
        param("log 1000", "Rational", "3", id="log-bare-defaults-to-ten"),
        param("log_{2}10", "float", 3.321928094887362, id="log-inexact-stays-float"),
        param("log_{2}8 * 2", "Rational", "6", id="log-binds-one-operand"),
        # ----------------------------
        # both directions of a base and its own logarithm, subscripted or implicit
        # ----------------------------
        param("2^{log_{2}8}", "int", "8", id="base-pow-its-own-log"),
        param("3^{log_{3}81}", "int", "81", id="base-pow-its-own-log-three"),
        param("log_{2}(2^{62})", "int", "62", id="log-of-its-own-power-past-int64"),
        param("log_{3}(3^{5})", "int", "5", id="log-of-its-own-power"),
        # Without a base script the log stays an ordinary prefix op, so its value is computed
        # before it runs and the token rule has nothing left to read: 10^{21} is a BigInt, whose
        # log is the integer 21.
        param("log(10^{21})", "int", "21", id="log-of-its-own-power-implicit-base"),
        param("2^{log_{3}9}", "float", 4.0, id="log-inverse-declines-other-base"),
        param("log_{2}(3^{5})", "float", 7.924812503605781, id="log-of-power-declines-other-base"),
        # A wrapped exponent keeps its log's own base, so the base matches only that one.
        param(
            "10^{(log_{2}(5))}",
            "float",
            209.8592395866663,
            id="log-inverse-wrapped-exponent-other-base",
        ),
        param(
            "(10)^{(log_{2}(5))}",
            "float",
            209.8592395866663,
            id="log-inverse-wrapped-both-other-base",
        ),
        param(
            "(10)^{(log_{e}(5))}", "float", 40.685336511973766, id="log-inverse-wrapped-both-base-e"
        ),
        param("(e)^{(log_{e}(5))}", "int", "5", id="log-inverse-wrapped-both-exact"),
        # An empty exponent is zero, so the log is of one.
        param("log_{2}(2^{})", "Rational", "0", id="log-of-power-empty-exponent"),
        param("log_{(2)}(2^{})", "Rational", "0", id="log-of-power-wrapped-base-empty-exponent"),
        param("log_{e}((e)^{})", "float", 0.0, id="log-of-power-wrapped-e-empty-exponent"),
        # A negative base is structurally self-matching but the logarithm rejects it, so the
        # shortcut must decline and fall through to the same complex answer the numeric path
        # gives for a base it never matched.
        param(
            "log_{(-2)}((-2)^{3})",
            "complex",
            (1.0928406470908163, -0.42078724841586035),
            id="log-of-power-negative-base-declines-to-numeric",
        ),
        # A negative base takes its principal value whatever the value's sign (#301).
        param(
            "log_{-2}(8)",
            "complex",
            (0.1392609706362244, -0.6311808726237906),
            id="log-negative-base-positive-value",
        ),
        param(
            "log_{-2}(4)",
            "complex",
            (0.09284064709081626, -0.4207872484158604),
            id="log-negative-base-even-power-value",
        ),
        param("log_{-1}(5)", "complex", (0.0, -0.5122999987267761), id="log-base-minus-one"),
        param(
            "log_{-π}(5)",
            "complex",
            (0.16479158134795802, -0.4522534335268495),
            id="log-negative-double-base",
        ),
        param(
            "log_{-10^{400}}(5)",
            "BigComplex",
            "0.001747404680629329-5.960294067108029e-06i",
            id="log-negative-bigreal-base",
        ),
        # log_b(b^k) is k only where k ln(b) is the principal ln(b^k): never at a negative or
        # complex base, where i^{5} is i and log_{i} of it is 1 (#301).
        param(
            "log_{-2}((-2)^{2})",
            "complex",
            (0.09284064709081626, -0.4207872484158604),
            id="log-of-power-negative-base-even-exponent",
        ),
        param("log_{i}(i^{5})", "complex", (1.0, 0.0), id="log-of-power-complex-base"),
        param("log_{i}(i^{4})", "complex", (0.0, 0.0), id="log-of-power-complex-base-to-one"),
        param(
            "log_{-1/2}(1/4)",
            "complex",
            (0.09284064709081626, 0.4207872484158604),
            id="log-negative-fraction-base",
        ),
        param(
            "log_{-0.5}(0.25)",
            "complex",
            (0.09284064709081626, 0.4207872484158604),
            id="log-negative-decimal-base",
        ),
        param(
            "log_{-1/2}((-1/2)^{2})",
            "complex",
            (0.09284064709081626, 0.4207872484158604),
            id="log-of-power-negative-fraction-base",
        ),
        # A complex exponent leaves the principal strip at a positive base too: 10 ln 2 is past π.
        param(
            "log_{2}(2^{10i})",
            "complex",
            (0.0, 0.9352797163456124),
            id="log-of-power-complex-exponent",
        ),
        # gcd and lcm of a whole operand past int64 (#247)
        param("gcd(1e19,10)", "int", "10", id="gcd-double-past-2-63"),
        param("gcd(-1e19,5)", "int", "5", id="gcd-negative-double-past-2-63"),
        param("gcd(1e19,3)", "int", "1", id="gcd-double-past-2-63-coprime"),
        param("gcd(10000000000000000000,3)", "int", "1", id="gcd-literal-past-int64"),
        param("gcd(10^19+2,3)", "int", "3", id="gcd-bigreal-past-int64"),
        param("gcd(3^{40}/3^{39},6)", "int", "3", id="gcd-bigreal-exact-quotient"),
        param("lcm(3^{40}/3^{39},4)", "int", "12", id="lcm-bigreal-exact-quotient"),
        param("gcd(7^{30}/7^{29},21)", "int", "7", id="gcd-bigreal-exact-quotient-7"),
        param("gcd((1/3)^{40}*3^{41},6)", "int", "3", id="gcd-bigreal-noise-under-integer"),
        param("gcd((3^{60})^{1/60},6)", "int", "3", id="gcd-bigreal-root-power"),
        param("gcd((2^{90})^{1/3},6)", "int", "2", id="gcd-bigreal-root-power-cube"),
        param("gcd(\\sqrt{3^{42}},3)", "int", "3", id="gcd-bigreal-sqrt-noise"),
        param(
            "gcd(2^265,2^264)",
            "BigInt",
            "29642774844752946028434172162224104410437116074403984394101141506025761187823616",
            id="gcd-powers-of-two-tokens",
        ),
        param(
            "lcm(2^265,2^264)",
            "BigInt",
            "59285549689505892056868344324448208820874232148807968788202283012051522375647232",
            id="lcm-powers-of-two-tokens",
        ),
        param(
            "gcd(100!,99!)",
            "BigInt",
            "933262154439441526816992388562667004907159682643816214685929638952175999932299156089414639761565182862536979208272237582511852109168640000000000000000000000",
            id="gcd-factorial-tokens",
        ),
        param(
            "lcm(3^{254},7^{169},7)",
            "BigInt",
            "1024159177813073362318462236080592522262786941671235998571732643159082322419459089904507138875521164173194657665271264582127112308660979456252659982938874867185161261184700970290673083082099739750398524532005045377071964203345412287220848425984418442514065269509583",
            id="lcm-power-tokens-folded-again",
        ),
        param(
            "lcm(10^{70}+1,10^{70}+3,10^{70}+7,10^{70}+1)",
            "BigInt",
            "1000000000000000000000000000000000000000000000000000000000000000000001100000000000000000000000000000000000000000000000000000000000000000000310000000000000000000000000000000000000000000000000000000000000000000021",
            id="lcm-past-bigreal-digits-folded-again",
        ),
        param("lcm(2^{6000},3^{5000})", "BigInt", str(2**6000 * 3**5000), id="lcm-under-bit-bound"),
        param(
            "lcm(19^{3857},1)",
            "BigInt",
            str(Context(prec=MAX_PREC).power(19, 3857)),
            id="lcm-power-at-bit-bound",
        ),
        param(
            "\\sum_{n=1}^{(3^{60})^{1/60}} n", "Rational", "6", id="sum-bigreal-root-power-bound"
        ),
        param(
            "\\sum_{n=1}^{(1/3)^{40}*3^{41}} n",
            "Rational",
            "6",
            id="sum-bigreal-noise-under-integer-bound",
        ),
        param("\\sum_{n=1}^{3^{40}/3^{39}} n", "Rational", "6", id="sum-bigreal-exact-upper-bound"),
        param(
            "\\prod_{n=1}^{3^{40}/3^{39}} n", "Rational", "6", id="prod-bigreal-exact-upper-bound"
        ),
        param(
            "\\sum_{n=3^{40}/3^{39}}^{5} n", "Rational", "12", id="sum-bigreal-exact-lower-bound"
        ),
        param("sum(1,2,3)", "int", "6", id="reduction-guard-sum-int64"),
        param("prod(1,2,3)", "int", "6", id="reduction-guard-prod-int64"),
        param("Π(1,2,3)", "int", "6", id="reduction-guard-prod-symbol"),
        param(
            "sum(9223372036854775807,1,-1)",
            "int",
            "9223372036854775807",
            id="reduction-guard-sum-int64-back-in-range",
        ),
        param(
            "\\sum_{n=1}^{3} 9007199254740993",
            "Rational",
            "27021597764222979",
            id="reduction-guard-closed-form-in-int64",
        ),
        param(
            "\\prod_{n=1}^{30} n",
            "BigInt",
            "265252859812191058636308480000000",
            id="reduction-guard-prod-big",
        ),
        param(
            "\\sum_{n=1}^{5} 10^{20}*sin(nπ/2)",
            "BigInt",
            "1" + "0" * 20,
            id="closed-form-past-int64-periodic-trig-coefficient",
        ),
        param("\\sum_{n=1}^{5} max(0.5n, 1.5)", "float", 9.0, id="iterated-sum-call-arg"),
        param("\\sum_{n=1}^{4} mean([0.5n, 1.5])", "float", 5.5, id="iterated-sum-collection"),
        param("\\sum_{n=1}^{3} 10^{log(0.5n)}", "Rational", "3", id="iterated-sum-exact-log"),
        param(
            "\\sum_{n=1}^{3} (max(n,2)+\\sum_{m=1}^{4} sin(0.5m)+\\sum_{m=1}^{4} cos(1.5m))",
            "float",
            16.173424387386035,
            id="iterated-sum-closed-inner-sums",
        ),
        param(
            "\\sum_{n=1}^{3} (\\sum_{m=1}^{4} sin((m+1)/2)+\\sum_{m=1}^{4} cos((m+2)/3))",
            "float",
            10.831215110853602,
            id="iterated-sum-closed-inner-sums-paren-args",
        ),
        param("sum(1e308i,1e308i)", "BigComplex", "2e+308i", id="reduction-past-double-sum-imag"),
        param("prod(1e200i,1e200i)", "BigComplex", "-1e+400", id="reduction-past-double-prod-imag"),
        param(
            "sum(1e308+1e308i,1e308)",
            "BigComplex",
            "2e+308+1e+308i",
            id="reduction-past-double-sum-complex",
        ),
        param("mean(1e308i,1e308i)", "BigComplex", "1e+308i", id="reduction-past-double-mean-imag"),
        param(
            "mean(2,5e-324i)",
            "BigComplex",
            "1+2.5",
            id="reduction-past-double-mean-imag-part-subnormal",
        ),
        param("sum(1e308,1e308,-1e308,-1e308)", "int", "0", id="reduction-overflow-back-to-zero"),
        param("sum([2^{64},-2^{64}])", "int", "0", id="reduction-bigint-sum-back-within-int64"),
        # A closed form past 2^53 stays exact: a rational slope's angles are reduced exactly (#352).
        param(
            "\\sum_{n=10^{20}+1}^{10^{20}+1} sin(n)",
            "BigReal",
            "0.294228171296185",
            id="closed-trig-one-term-past-2-53",
        ),
        param(
            "\\sum_{n=1}^{3} sin(n+10^{20})",
            "BigReal",
            "2.00402921583459",
            id="closed-trig-phase-past-2-53",
        ),
        param(
            "\\sum_{n=9223372036854775807}^{9223372036854775807} sin(n)",
            "BigReal",
            "0.530335266220223",
            id="closed-trig-at-int64-max",
        ),
        param(
            "\\sum_{n=9223372036854775807}^{9223372036854775807} mod(n,7)",
            "Rational",
            "0",
            id="brute-sum-ends-at-int64-max",
        ),
        param(
            "\\sum_{n=1}^{10^{400}} sin(0*n+1)",
            "BigReal",
            "8.414709848078965e+399",
            id="closed-trig-constant-past-double",
        ),
        param(
            "\\sum_{n=1}^{100000} (6*π*n^{2}-400002*π*n+π/100000)",
            "float",
            math.pi,
            id="closed-symbolic-poly-like-symbols-cancel",
        ),
        param(
            "\\sum_{n=1}^{3} 2^{20000}",
            "BigReal",
            "1.19408305210139",
            id="brute-sum-power-past-the-bigint-bound",
        ),
        param(
            "\\sum_{n=1}^{3} (2*π)^{30}",
            "float",
            3 * (2 * math.pi) ** 30,
            id="brute-sum-symbolic-power-past-the-degree-cap",
        ),
        param(
            "\\sum_{n=1}^{10^{400}} π*n",
            "BigReal",
            "1.570796326794897e+800",
            id="closed-symbolic-poly-past-double",
        ),
        param(
            "\\sum_{n=1}^{10^{400}} (π*n+10^{400})",
            "BigReal",
            "2.570796326794897e+800",
            id="closed-symbolic-poly-plus-rational-past-double",
        ),
        param(
            "\\sum_{n=1}^{10^{400}} (π*n-10^{400})",
            "BigReal",
            "5.707963267948966e+799",
            id="closed-symbolic-poly-minus-rational-past-double",
        ),
        param(
            "\\sum_{n=1}^{10^{19}+1} ((1-π)+(π-2))^{n}",
            "BigReal",
            "-1",
            id="closed-geometric-real-odd-count-past-2-53",
        ),
        param(
            "\\sum_{n=1}^{300} 2^{n}",
            "BigInt",
            "4074071952668972172536891376818756322102936787331872501272280898708762599526673412366794750",
            id="closed-geometric-keeps-every-digit",
        ),
        param("var(1e308,1e308)", "BigReal", "0", id="reduction-overflow-var-zero"),
        param("std(1e308,1e308)", "BigReal", "0", id="reduction-overflow-std-zero"),
        param(
            "mean(1e308i,1e308i,-1e308i,-1e308i)",
            "BigComplex",
            "0+0i",
            id="reduction-overflow-mean-imag-zero",
        ),
        param(
            "var(1.9e-200,1.9e-200,1.9e-200)", "float", 0.0, id="reduction-guard-var-constant-tiny"
        ),
        param("min(5e-324,1)", "float", 5e-324, id="reduction-guard-min-subnormal-item"),
        param("mean(1,2)", "float", 1.5, id="reduction-guard-mean"),
        param("median(1,2)", "float", 1.5, id="reduction-guard-median"),
        param("var(1,2,3)", "float", 1.0, id="reduction-guard-var"),
        param(
            "median(9007199254740993,9007199254740995,1)",
            "int",
            "9007199254740993",
            id="reduction-guard-median-odd-past-2-53",
        ),
        param("var(9007199254740993,9007199254740995)", "float", 2.0, id="var-int64-past-2-53"),
        param("varp(9007199254740993,9007199254740995)", "float", 1.0, id="varp-int64-past-2-53"),
        param(
            "std(9007199254740993,9007199254740995)",
            "float",
            1.4142135623730951,
            id="std-int64-past-2-53",
        ),
        param(
            "var(9223372036854775807,9223372036854775805)", "float", 2.0, id="var-int64-near-max"
        ),
        param(
            "var(9007199254740992,9007199254740991)", "float", 0.5, id="var-int64-mean-half-at-2-53"
        ),
        param(
            "varp(9007199254740992,9007199254740991)",
            "float",
            0.25,
            id="varp-int64-mean-half-at-2-53",
        ),
        param(
            "var(4503599627370496,4503599627370497)", "float", 0.5, id="var-int64-total-past-2-53"
        ),
        param(
            "var(9007199254740993,9007199254740993)",
            "float",
            0.0,
            id="var-int64-constant-past-2-53",
        ),
        param(
            "sum(1e-320i,1i,-1i)", "BigComplex", "1e-320i", id="reduction-wide-sum-keeps-small-imag"
        ),
        param("mean(0.5,-0.5)", "float", 0.0, id="reduction-guard-mean-zero"),
        param("sum(0.5,-0.5)", "float", 0.0, id="reduction-guard-sum-zero"),
        param("mean((0.5,1),(-0.5,1))", "Point", (0.0, 1.0), id="reduction-guard-point-zero-part"),
        param("var(1.5,1.5,1.5)", "float", 0.0, id="reduction-guard-var-constant"),
        param("min(0,1.5)", "float", 0.0, id="reduction-guard-min-zero-item"),
        param("median(-0.5,0.5)", "float", 0.0, id="reduction-guard-median-zero"),
        param(
            "max(1e308,1.7e308)",
            "BigInt",
            "17" + "0" * 307,
            id="reduction-guard-max-near-double-max",
        ),
        param(
            "sum(1e-320i,1e-320i)",
            "BigComplex",
            "2e-320i",
            id="reduction-past-double-sum-imag-subnormal",
        ),
        param(
            "mean(5e-324i,0)",
            "BigComplex",
            "2.5e-324i",
            id="reduction-past-double-mean-imag-subnormal",
        ),
        param("gcd(10^20+5,15)", "int", "15", id="gcd-bigreal-odd-past-int64"),
        param("gcd(3^40,3^39)", "int", "4052555153018976267", id="gcd-powers-of-three-past-int64"),
        param("gcd(2^62,4)", "int", "4", id="gcd-two-to-62"),
        param("gcd(2^63-1,2^62)", "int", "1", id="gcd-int64-max-and-two-to-62"),
        param("gcd(12,10^19+2)", "int", "6", id="gcd-int64-beside-bigreal"),
        param("gcd(-10^19,4)", "int", "4", id="gcd-negative-bigreal"),
        param("gcd(√(10^{40}),3)", "int", "1", id="gcd-sqrt-result-past-int64"),
        param("gcd(1e23,10)", "int", "10", id="gcd-double-shortest-decimal"),
        param("gcd(10^400,3)", "int", "1", id="gcd-past-double-range"),
        param("gcd(10^60+1,10^60)", "int", "1", id="gcd-sixty-digits"),
        param("gcd(2^265,3)", "int", "1", id="gcd-power-token-coprime"),
        param("gcd(2^265,12)", "int", "4", id="gcd-power-token-beside-int"),
        param("gcd(3^400,3)", "int", "3", id="gcd-power-token-past-bigreal-digits"),
        param("gcd(0^{4294967296},5)", "int", "5", id="gcd-power-token-zero-base"),
        param("gcd(2^265,1e19)", "int", "524288", id="gcd-power-token-beside-double"),
        param("gcd(-2^{265},3)", "int", "1", id="gcd-power-token-negated"),
        param("gcd((-2)^{265},3)", "int", "1", id="gcd-power-token-negative-base"),
        param("gcd((2^{265}),12)", "int", "4", id="gcd-power-token-in-parens"),
        param("gcd(-5!,6)", "int", "6", id="gcd-factorial-token-negated"),
        param("gcd(2^{},3)", "int", "1", id="gcd-power-empty-exponent"),
        param("gcd(e^{ln(3^{50})},3)", "int", "3", id="gcd-power-log-identity-first"),
        param("gcd(2^{265},6/3)", "int", "2", id="gcd-power-token-beside-whole-fraction"),
        param("lcm(0,0)", "int", "0", id="lcm-zeros"),
        param("gcd(2^{9223372036854775807},2)", "int", "2", id="gcd-power-past-bit-bound-modulo"),
        param("gcd(2^{9223372036854775807},12)", "int", "4", id="gcd-power-past-bit-bound-twelve"),
        param(
            "gcd(4611686018427387904^{4611686018427387904},2)",
            "int",
            "2",
            id="gcd-power-past-bit-bound-huge-base",
        ),
        param("gcd(7^{6148914691236517206},7)", "int", "7", id="gcd-power-past-bit-bound-seven"),
        param("lcm(0,2^{9223372036854775807})", "int", "0", id="lcm-zero-beside-power-past-bound"),
        param("gcd(4^{600.5},6)", "int", "2", id="gcd-power-whole-root-exponent"),
        param("gcd(1e18*1.2345678901234567,100)", "int", "100", id="gcd-exact-product-past-2-53"),
        param("lcm(0,10^19)", "int", "0", id="lcm-zero-beside-bigreal"),
        param("lcm(2^{16000},3^{10000},0)", "int", "0", id="lcm-zero-after-step-past-bound"),
        param("gcd(2^{3})", "int", "8", id="gcd-power-token-alone"),
        param("lcm(2^{3})", "int", "8", id="lcm-power-token-alone"),
        param("gcd(0,2^{3})", "int", "8", id="gcd-power-token-beside-zero"),
        param("gcd(2^{3},0)", "int", "8", id="gcd-power-token-then-zero"),
        param("lcm(1,2^{3})", "int", "8", id="lcm-power-token-beside-one"),
        param("lcm(2^{3},0)", "int", "0", id="lcm-power-token-then-zero"),
        param("gcd(5!)", "int", "120", id="gcd-factorial-token-alone"),
        param("lcm(0!)", "int", "1", id="lcm-factorial-token-zero"),
        param("gcd(2^{0})", "int", "1", id="gcd-power-token-zero-exponent"),
        param("gcd(-9223372036854775807-1,2)", "int", "2", id="gcd-int64-min-with-two"),
        param("gcd(-5)", "int", "5", id="gcd-single-negative"),
        param("lcm(-5)", "int", "5", id="lcm-single-negative"),
        param("lcm(-9223372036854775807-1,0)", "int", "0", id="lcm-int64-min-with-zero"),
        # An integer past 2^53 next to a complex (#240)
        param(
            "sin(9007199254740993+i)",
            "BigComplex",
            "-1.39402519931826",
            id="sin-int-past-2-53-plus-i",
        ),
        param(
            "asin(9007199254740993+i)",
            "BigComplex",
            "1.57079632679489",
            id="asin-int-past-2-53-plus-i",
        ),
        param(
            "9007199254740992+i",
            "complex",
            (9007199254740992.0, 1.0),
            id="two-53-plus-i-stays-complex",
        ),
        param(
            "9007199254740992i",
            "complex",
            (0.0, 9007199254740992.0),
            id="two-53-imaginary-stays-complex",
        ),
        param(
            "9007199254740993+1/2",
            "Rational",
            "18014398509481987/2",
            id="int-past-2-53-plus-half-stays-rational",
        ),
        param(
            "9007199254740993/2+i",
            "complex",
            (4503599627370496.0, 1.0),
            id="fraction-past-2-53-plus-i-stays-complex",
        ),
        param(
            "sqrt(-9007199254740993)",
            "complex",
            (0.0, 94906265.62425156),
            id="sqrt-negative-int-past-2-53-stays-complex",
        ),
        # Pinned 2026-12-01: the lift brings it from (0.85-0.52j) to near i; an exact power of i
        # is its own change.
        param(
            "i^{9007199254740993}",
            "BigComplex",
            "1.47331573988278e-35+1i",
            id="i-power-past-2-53",
        ),
        # A whole result is a BigInt past int64 and narrows back under it (#352).
        param("e^{3^{40}/3^{39}}", "float", 20.085536923187668, id="e-pow-power-quotient"),
        param("(10^308*10)/(10^309)", "int", "1", id="pow-boundary-divides-exactly"),
        param("atan(10^{400}-10^{400})", "float", 0.0, id="atan-of-power-difference-zero"),
        param("trunc(9*10^{400}/(3*10^{400}))", "float", 3.0, id="trunc-exact-quotient-scientific"),
        param(
            "(-8)^{3001/3}+2^{3001}",
            "int",
            "0",
            id="pow-negative-base-rational-root-past-double-diff",
        ),
        param("8^{3001/3}-2^{3001}", "int", "0", id="pow-rational-root-past-double-diff"),
        param("(8)⌄(3/3001)-2^{3001}", "int", "0", id="root-rational-root-past-double-diff"),
        param("3037000499²-9223372030926249001", "Rational", "0", id="sqr-near-i64-max-diff"),
        param("2097151³-9223358842721533951", "Rational", "0", id="cube-near-i64-max-diff"),
        param("(3^{20})³-3^{60}", "int", "0", id="cube-of-power-diff"),
        param("3037000499^{2}-9223372030926249001", "Rational", "0", id="pow-near-i64-max-diff"),
        param(
            "3037000500^2",
            "BigInt",
            "9223372037000250000",
            id="pow-whole-exponent-past-int64-stays-bigint",
        ),
        param("⏨(19)", "BigInt", "1" + "0" * 19, id="pow10-whole-past-int64-stays-bigint"),
        param("lcm(10^19,3)-3*10^19", "int", "0", id="lcm-power-result-diff"),
        param("lcm(1e19,2)-10^19", "int", "0", id="lcm-double-past-2-63-diff"),
        param("gcd(0,10^19)-10^19", "int", "0", id="gcd-zero-beside-power-diff"),
        param("gcd(1e300,1e299)-10^299", "int", "0", id="gcd-double-1e300-diff"),
        param("mod(5,10^{80})", "int", "5", id="mod-small-dividend-wide-divisor"),
        param("mod(10^{72}-1,7)", "int", "0", id="mod-just-under-the-line"),
        param("mod(2^{70},7)", "int", "2", id="mod-power-under-the-line"),
        param(
            "intdiv(2^{300},999999937)",
            "BigInt",
            str(2**300 // 999999937),
            id="intdiv-power-past-bigreal-digits",
        ),
        param(
            "intdiv(10^{100}+1,3)",
            "BigInt",
            str((10**100 + 1) // 3),
            id="intdiv-sum-past-bigreal-digits",
        ),
        param("10^309 - 1", "BigInt", "9" * 309, id="bigint-minus-rational"),
        param("2 * 10^309", "BigInt", "2" + "0" * 309, id="rational-times-bigint"),
        param("2^1024", "BigInt", str(2**1024), id="pow-2-1024"),
        param("10^400", "BigInt", "1" + "0" * 400, id="pow-10-400"),
        param("3^700", "BigInt", str(3**700), id="pow-3-700"),
        param("mod(10^{100}+1,3)", "int", "2", id="mod-sum-past-bigreal-digits"),
        param("mod(10^{72}+1,7)", "int", "2", id="mod-at-the-line-plus-one"),
        param("3^{40}/3^{39}", "int", "3", id="div-exact-3-40-over-3-39"),
        param("\\frac{3^{40}}{3^{39}}", "int", "3", id="div-exact-frac"),
        param("7^{30}/7^{29}", "int", "7", id="div-exact-7"),
        param("11^{20}/11^{19}", "int", "11", id="div-exact-11"),
        param("(2*3^{40})/3^{39}", "int", "6", id="div-exact-twice"),
        param("3^{40}/3", "int", "4052555153018976267", id="div-exact-by-int64"),
        param("3^{40}/3^{38}", "int", "9", id="div-exact-9"),
        param("2^{70}/2^{69}", "int", "2", id="div-exact-power-of-two"),
        param("10^{60}/10^{59}", "int", "10", id="div-exact-power-of-ten"),
        param("((3^{40}/3^{39})/3)^{10^{60}}", "int", "1", id="div-exact-power-3"),
        param("((11^{20}/11^{19})/11)^{10^{60}}", "int", "1", id="div-exact-power-11"),
        param("((10^{60}/10^{59})/10)^{10^{60}}", "int", "1", id="div-exact-power-of-ten-power"),
        param("(3^{40}/3^{39})!", "int", "6", id="div-exact-factorial"),
        param("gamma(3^{40}/3^{39})", "int", "2", id="div-exact-gamma"),
        param("(7^{30}/7^{29})!", "int", "5040", id="div-exact-factorial-7"),
        param("(11^{20}/11^{19})!", "int", "39916800", id="div-exact-factorial-11"),
        param("(13^{20}/13^{19})!", "int", "6227020800", id="div-exact-factorial-13"),
        param("((2*3^{40})/3^{39})!", "int", "720", id="div-exact-factorial-twice"),
        param("intdiv(3^{40}/3^{39},1)", "int", "3", id="div-exact-intdiv"),
        param("intdiv(11^{20}/11^{19},1)", "int", "11", id="div-exact-intdiv-11"),
        param("intdiv(6,3^{40}/3^{39})", "int", "2", id="div-exact-intdiv-divisor"),
        param("8^{62/3}", "int", "4611686018427387904", id="pow-exact-root-at-i64-bound"),
        param("(8)⌄(3/62)", "int", "4611686018427387904", id="root-at-i64-bound"),
        param("\\root{8}{3/62}", "int", "4611686018427387904", id="latex-root-at-i64-bound"),
        param("mod(3^{40}/3^{39},3)", "Rational", "0", id="div-exact-mod"),
        param("mod(7^{30}/7^{29},7)", "Rational", "0", id="div-exact-mod-7"),
        param("mod(3,3^{40}/3^{39})", "Rational", "0", id="div-exact-mod-divisor"),
        param("mod((-3^{40})/3^{39},3)", "Rational", "0", id="div-exact-mod-negative"),
        param("ln((3^{40}/3^{39})/3)", "float", 0.0, id="div-exact-ln-3"),
        param("ln((\\frac{3^{40}}{3^{39}})/3)", "float", 0.0, id="div-exact-ln-frac"),
        param("ln((7^{30}/7^{29})/7)", "float", 0.0, id="div-exact-ln-7"),
        param("ln((11^{20}/11^{19})/11)", "float", 0.0, id="div-exact-ln-11"),
        param("ln((2^{70}/2^{69})/2)", "float", 0.0, id="div-exact-ln-power-of-two"),
        param("3^{80}/3^{40}", "BigInt", "12157665459056928801", id="div-exact-past-int64"),
        param("27^{41/3}", "BigInt", "36472996377170786403", id="pow-exact-root-past-i64"),
        param("27^{40/3}", "BigInt", "12157665459056928801", id="pow-exact-root-past-i64-40"),
        param("8^{70/3}", "BigInt", "1180591620717411303424", id="pow-exact-root-past-i64-two"),
        param("4^{65/2}", "BigInt", "36893488147419103232", id="pow-exact-square-root-past-i64"),
        param("4^{32.5}", "BigInt", "36893488147419103232", id="pow-exact-root-decimal-exponent"),
        param(
            "1000000^{19/6}",
            "BigInt",
            "10000000000000000000",
            id="pow-exact-sixth-root-past-i64",
        ),
        param(
            "(27)⌄(3/41)",
            "BigInt",
            "36472996377170786403",
            id="root-fractional-degree-past-i64",
        ),
        param(
            "(4)⌄(2/65)",
            "BigInt",
            "36893488147419103232",
            id="root-fractional-degree-square-past-i64",
        ),
        param(
            "(8)⌄(3/70)",
            "BigInt",
            "1180591620717411303424",
            id="root-fractional-degree-two-past-i64",
        ),
        param(
            "4052555153018976267^{4/3}",
            "BigInt",
            "6461081889226673298932241",
            id="pow-exact-root-of-base-past-2-53",
        ),
        param(
            "(3037000500)⌄(1/2)",
            "BigInt",
            "9223372037000250000",
            id="root-half-degree-past-i64",
        ),
        param(
            "\\root{27}{3/41}",
            "BigInt",
            "36472996377170786403",
            id="latex-root-fractional-degree-past-i64",
        ),
        param(
            "\\root{4}{2/65}",
            "BigInt",
            "36893488147419103232",
            id="latex-root-square-degree-past-i64",
        ),
        param(
            "\\root{8}{3/70}",
            "BigInt",
            "1180591620717411303424",
            id="latex-root-degree-two-past-i64",
        ),
        param("(1000000)⌄(6/19)", "BigInt", "10000000000000000000", id="root-sixth-past-i64"),
        param(
            "\\root{1000000}{6/19}",
            "BigInt",
            "10000000000000000000",
            id="latex-root-sixth-past-i64",
        ),
        param(
            "27^{\\frac{41}{3}}",
            "BigInt",
            "36472996377170786403",
            id="pow-frac-exact-root-past-i64",
        ),
        param(
            "\\root{27}{\\frac{3}{41}}",
            "BigInt",
            "36472996377170786403",
            id="latex-root-frac-degree-past-i64",
        ),
        param(
            "(-27)^{41/3}",
            "BigInt",
            "-36472996377170786403",
            id="pow-negative-exact-root-past-i64",
        ),
        param(
            "\\root{-27}{3/41}",
            "BigInt",
            "-36472996377170786403",
            id="latex-root-negative-past-i64",
        ),
        param(
            "(-27)⌄(3/41)",
            "BigInt",
            "-36472996377170786403",
            id="root-negative-degree-past-i64",
        ),
        param(
            "(-8)^{70/3}",
            "BigInt",
            "1180591620717411303424",
            id="pow-negative-even-power-past-i64",
        ),
        param(
            "sum(9223372036854775807,1)",
            "BigInt",
            "9223372036854775808",
            id="sum-int64-past-max",
        ),
        param(
            "prod(9223372036854775807,2)",
            "BigInt",
            "18446744073709551614",
            id="prod-int64-past-max",
        ),
        param(
            "sum(9223372036854775807,9223372036854775807)",
            "BigInt",
            "18446744073709551614",
            id="sum-int64-twice-max",
        ),
        param(
            "sum(-9223372036854775807,-2)",
            "BigInt",
            "-9223372036854775809",
            id="sum-int64-past-min",
        ),
        param(
            "sum(-9223372036854775807,-9223372036854775807)",
            "BigInt",
            "-18446744073709551614",
            id="sum-int64-twice-min",
        ),
        param(
            "\\sum_{n=1}^{2} 9223372036854775807",
            "BigInt",
            "18446744073709551614",
            id="closed-form-past-int64-sum-constant",
        ),
        param(
            "\\prod_{n=1}^{2} 9223372036854775807",
            "BigInt",
            "85070591730234615847396907784232501249",
            id="closed-form-past-int64-prod-constant",
        ),
        param(
            "\\prod_{n=1}^{2} 3037000500",
            "BigInt",
            "9223372037000250000",
            id="closed-form-past-int64-prod-just-past",
        ),
        param(
            "\\sum_{n=1}^{4294967296} n",
            "BigInt",
            "9223372039002259456",
            id="closed-form-past-int64-faulhaber",
        ),
        param(
            "\\sum_{n=1}^{3} n*4611686018427387904",
            "BigInt",
            "27670116110564327424",
            id="closed-form-past-int64-faulhaber-coefficient",
        ),
        param(
            "\\prod_{n=1}^{3} 10^{20}*2^{n}",
            "BigInt",
            "64" + "0" * 60,
            id="closed-form-past-int64-geometric-coefficient",
        ),
        param(
            "\\prod_{n=1}^{30} 1/2*2^{n}",
            "BigInt",
            str(2**435),
            id="closed-prod-fraction-cancels-to-an-integer",
        ),
        # A whole root, factorial or log of an integer is an integer, not a BigReal (#352).
        param("(8*10^300)⌄3-2*10^100", "int", "0", id="root-cube-8e300-diff"),
        param("(-8*10^300)⌄3+2*10^100", "int", "0", id="root-cube-minus-8e300-diff"),
        param("(10^300)⌄3-10^100", "int", "0", id="root-cube-1e300-diff"),
        param("(10^400)⌄4-10^100", "int", "0", id="root-fourth-1e400-diff"),
        param("(32*10^500)⌄5-2*10^100", "int", "0", id="root-fifth-32e500-diff"),
        param("(10^600)⌄6-10^100", "int", "0", id="root-sixth-1e600-diff"),
        param("(4*10^200)⌄2-2*10^100", "int", "0", id="root-square-4e200-diff"),
        param(
            "(8*10^300)⌄(9*10^400/(3*10^400))-2*10^100", "int", "0", id="root-quotient-degree-diff"
        ),
        param("mod(30!+1,31)", "int", "0", id="mod-sum-under-exact-digits"),
        param("(3^{60})^{1/60}", "Rational", "3", id="root-power"),
        param("floor((3^{60})^{1/60})", "float", 3.0, id="root-power-floor"),
        param("trunc((3^{60})^{1/60})", "float", 3.0, id="root-power-trunc"),
        param("ceil((3^{60})^{1/60})", "float", 3.0, id="root-power-ceil"),
        param("intdiv((3^{60})^{1/60},1)", "int", "3", id="root-power-intdiv"),
        param("mod((3^{60})^{1/60},3)", "Rational", "0", id="root-power-mod"),
        param("((3^{60})^{1/60})!", "int", "6", id="root-power-factorial"),
        param("gamma((3^{60})^{1/60})", "int", "2", id="root-power-gamma"),
        param("ln((3^{60})^{1/60}/3)", "float", 0.0, id="root-power-ln"),
        param("(3^{60})^{-1/60}*3", "Rational", "1", id="root-power-negative-exponent"),
        param("(2^{90})^{1/3}", "Rational", "1073741824", id="root-power-cube"),
        param("floor((2^{90})^{1/3})", "float", 1073741824.0, id="root-power-cube-floor"),
        param("mod((2^{90})^{1/3},3)", "Rational", "1", id="root-power-cube-mod"),
        param(
            "(3^{60})^{59/60}", "BigInt", "14130386091738734504764811067", id="root-power-numerator"
        ),
        param("mod((3^{60})^{59/60},3)", "int", "0", id="root-power-numerator-mod"),
        param("(10^{40})^{1/2}", "BigInt", "100000000000000000000", id="root-power-square"),
        param("\\root{3^{60}}{3/2}", "BigInt", "12157665459056928801", id="fractional-degree"),
        param("mod(\\root{3^{60}}{3/2},3)", "int", "0", id="fractional-degree-mod"),
        param("(2^{90})⌄3", "int", "1073741824", id="root-power-cube-degree"),
        param("(3^{60})⌄60", "int", "3", id="root-power-sixtieth-degree"),
        param("\\root{2^{90}}{3}", "int", "1073741824", id="latex-root-power-cube"),
        param("\\root{3^{60}}{60}", "int", "3", id="latex-root-power-sixtieth"),
        param("(3^{60})^{\\frac{1}{60}}", "Rational", "3", id="pow-frac-root-power-sixtieth"),
        param("(2^{90})^{\\frac{1}{3}}", "Rational", "1073741824", id="pow-frac-root-power-cube"),
        param("intdiv(\\sqrt{3^{42}},1)", "int", "10460353203", id="sqrt-power-intdiv"),
        param("mod(\\sqrt{3^{42}},3)", "Rational", "0", id="sqrt-power-mod"),
        param("(\\sqrt{3^{42}}/3^{20})!", "int", "6", id="sqrt-power-factorial"),
        param("gamma(\\sqrt{3^{42}}/3^{20})", "int", "2", id="sqrt-power-gamma"),
        param("√((2^{63})²)-2^{63}", "int", "0", id="sqrt-square-303"),
        param("³√((10^{20})³)-10^{20}", "int", "0", id="cbrt-cube-303"),
        param("Γ(172)", "BigInt", str(math.factorial(171)), id="gamma-past-double-range"),
        param("√(2^{64})", "int", "4294967296", id="sqrt-of-power-past-i64"),
        param("(2^{64})^{1/2}", "Rational", "4294967296", id="half-power-of-power-past-i64"),
        param("√((100!)^{2})", "BigInt", str(math.factorial(100)), id="sqrt-of-factorial-squared"),
        param("log(10^{20})", "int", "20", id="log-of-power-of-ten-past-i64"),
        param("log_{3}(3^{100}*3)", "int", "101", id="log-base-three-past-i64"),
        param("(log(10^{20}))!", "int", "2432902008176640000", id="factorial-of-whole-log"),
        param(
            "3400!",
            "BigReal",
            "3.907684657837143e+10532",
            id="factorial-upper-half-past-bound",
        ),
        param("nCr(100,50)", "BigInt", "100891344545564193334812497256", id="ncr-past-i64"),
        # Past 2^53 an integer takes the BigInt arm, a cast would drop its last digits; 5 does not.
        param("trunc(4611686018427387905)", "int", "4611686018427387905", id="trunc-past-2-53"),
        param("floor(5)", "float", 5.0, id="floor-of-int-stays-double"),
        # A whole literal is the integer it writes, so these give that integer's exact type (#352).
        param("(1e300)⌄3", "BigInt", "1" + "0" * 100, id="root-cube-1e300"),
        param("(-1e300)⌄3", "BigInt", "-1" + "0" * 100, id="root-cube-minus-1e300"),
        param("(1e300)⌄(-3)", "BigReal", "1e-100", id="root-minus-cube-1e300"),
        param("(1e100)⌄7", "BigReal", "193069772888325", id="root-seventh-1e100"),
        param(
            "(1.7976931348623157e308)⌄2",
            "BigReal",
            "1.34078079299426e+154",
            id="root-square-double-max",
        ),
        param(
            "(4.042789004645595e299)⌄2", "BigReal", "6.358293013573372e+149", id="root-square-4e299"
        ),
        param(
            "(4.5699183073566334e170)⌄4",
            "BigReal",
            "4.623566508069751e+42",
            id="root-midpoint-fourth",
        ),
        param("mod(9e400,3e400)", "int", "0", id="mod-exact-division"),
        param("intdiv(9e400,3e400)", "int", "3", id="intdiv-exact-division"),
        param("mod(1e400,1e399)", "int", "0", id="mod-exact-division-power-of-ten"),
        param("intdiv(1e400,1e399)", "int", "10", id="intdiv-exact-division-power-of-ten"),
        param("trunc(9e400/3e400)", "float", 3.0, id="trunc-exact-quotient"),
        param("floor(9e400/3e400)", "float", 3.0, id="floor-exact-quotient"),
        param("ceil(9e400/3e400)", "float", 3.0, id="ceil-exact-quotient"),
        param(
            "(-8)^{9e400/3e400}", "Rational", "-512", id="pow-negative-base-exact-quotient-exponent"
        ),
        param("3^{40}-12157665459056928801", "int", "0", id="pow-past-i64-exact"),
        param("9223372036854775807+2-9223372036854775809", "int", "0", id="add-past-i64-exact"),
        param(
            "-9223372036854775807-2+9223372036854775809", "int", "0", id="sub-past-i64-min-exact"
        ),
        param("3037000500*3037000500-9223372037000250000", "int", "0", id="mul-past-i64-exact"),
        param("(-3)^{41}+36472996377170786403", "int", "0", id="pow-negative-past-i64-exact"),
        param("7^{23}-27368747340080916343", "int", "0", id="pow-seven-23-exact"),
        param(
            "9223372036854775807*9223372036854775807-85070591730234615847396907784232501249",
            "int",
            "0",
            id="mul-i64-max-squared-exact",
        ),
        param(
            "3^{40}*3^{40}-147808829414345923316083210206383297601",
            "int",
            "0",
            id="mul-past-i64-chain-exact",
        ),
        param(
            "intdiv(-9223372036854775807-1,-1)-9223372036854775808",
            "int",
            "0",
            id="intdiv-i64-min-by-minus-one-exact",
        ),
        param("intdiv(1e19,3)-3333333333333333333", "Rational", "0", id="intdiv-past-i64-exact"),
        param(
            "intdiv(-1e19,3)+3333333333333333333",
            "Rational",
            "0",
            id="intdiv-negative-past-i64-exact",
        ),
        param("3037000500²-9223372037000250000", "int", "0", id="sqr-past-i64-diff"),
        param("21!-51090942171709440000", "int", "0", id="factorial-21-diff"),
        param("22!-1124000727777607680000", "int", "0", id="factorial-22-diff"),
        param("25!-15511210043330985984000000", "int", "0", id="factorial-25-diff"),
        param("Γ(23)-1124000727777607680000", "int", "0", id="gamma-23-diff"),
        param("sqr(3037000500)-9223372037000250000", "int", "0", id="sqr-call-past-i64-diff"),
        param("3486784401³-42391158275216203514294433201", "int", "0", id="cube-past-i64-diff"),
        param("⏨23-100000000000000000000000", "int", "0", id="pow10-23-diff"),
        param("⏨30-1000000000000000000000000000000", "int", "0", id="pow10-30-diff"),
        param(
            "-(-9223372036854775807-1)+1-9223372036854775809", "int", "0", id="negate-i64-min-diff"
        ),
        param("(1e300*0)⌄3", "Rational", "0", id="root-cube-zero-radicand"),
        param(
            "100000000001234567890-1.0000000000123456789e20",
            "int",
            "0",
            id="scientific-past-double-digits-diff",
        ),
        param("lcm(10^19+2,4)-20000000000000000004", "int", "0", id="lcm-bigreal-past-int64-diff"),
        param(
            "gcd(3^200,3^100)-515377520732011331036461129765621272702107522001",
            "int",
            "0",
            id="gcd-power-tokens-three-diff",
        ),
        param(
            "lcm(10^30+1,10^30+3)-1000000000000000000000000000004000000000000000000000000000003",
            "int",
            "0",
            id="lcm-sixty-one-digits-diff",
        ),
        param(
            "gcd(-9223372036854775807-1)-9223372036854775808",
            "int",
            "0",
            id="gcd-int64-min-alone-diff",
        ),
        param(
            "lcm(-9223372036854775807-1,1)-9223372036854775808",
            "int",
            "0",
            id="lcm-int64-min-with-one-diff",
        ),
        param(
            "gcd(-9223372036854775807-1,0)-9223372036854775808",
            "int",
            "0",
            id="gcd-int64-min-with-zero-diff",
        ),
        param(
            "lcm(10^12,10^12+1)-1000000000001000000000000",
            "int",
            "0",
            id="lcm-int64-past-uint64-diff",
        ),
        param(
            "lcm(9223372036854775807,2)-18446744073709551614",
            "int",
            "0",
            id="lcm-past-int64-max-inside-uint64-diff",
        ),
        param(
            "lcm(2,3,5,7,11,13,17,19,23,29,31,37,41,43,47,53)-32589158477190044730",
            "int",
            "0",
            id="lcm-primes-hand-over-diff",
        ),
        param("mod(1e400,7)", "int", "4", id="mod-literal-held-whole"),
        param("mod(2e4932,7)", "int", "2", id="mod-literal-held-whole-at-the-bit-bound"),
        param("mod(1" + "0" * 400 + "e-1,7)", "int", "6", id="mod-whole-literal-negative-exponent"),
        param(
            "mod(2^{300},3" + "0" * 400 + "e-1)",
            "BigInt",
            str(2**300),
            id="mod-power-by-whole-literal-negative-exponent",
        ),
        param("mod(1" + "0" * 400 + ".0,7)", "int", "4", id="mod-whole-literal-point-zero"),
        param("mod(-1e400,7)", "int", "-4", id="mod-negative-literal-held-whole"),
        param("mod((1e400),7)", "int", "4", id="mod-parenthesised-literal-held-whole"),
        param("mod(1e400,3e400)-1e400", "int", "0", id="mod-literal-by-wider-literal-diff"),
        param(
            "mod(-1e400,3e400)+1e400", "int", "0", id="mod-negative-literal-by-wider-literal-diff"
        ),
        param("mod(1e100,1e400)", "BigInt", "1" + "0" * 100, id="mod-power-of-ten-by-wider-power"),
        param("sum(1e308,1e308)", "BigInt", "2" + "0" * 308, id="reduction-past-double-sum"),
        param("prod(1e200,1e200)", "BigInt", "1" + "0" * 400, id="reduction-past-double-prod"),
        param(
            "sum(-1e308,-1e308)",
            "BigInt",
            "-2" + "0" * 308,
            id="reduction-past-double-sum-negative",
        ),
        param(
            "sum(1e308,1e308,-1e308)",
            "BigInt",
            "1" + "0" * 308,
            id="reduction-past-double-sum-back-in-range",
        ),
        param(
            "sum(1.7976931348623157e308,1e292)",
            "BigInt",
            "17976931348623158" + "0" * 292,
            id="reduction-past-double-sum-just-past-max",
        ),
        param(
            "sum(1e308,1e308,9223372036854775807)",
            "BigInt",
            "2" + "0" * 289 + "9223372036854775807",
            id="reduction-past-double-sum-with-int64",
        ),
        param(
            "median(1.7e308,1.7e308)",
            "BigInt",
            "17" + "0" * 307,
            id="reduction-past-double-median-pair",
        ),
        param(
            "median(1e308,1.7e308)",
            "BigInt",
            "135" + "0" * 306,
            id="reduction-past-double-median-mean-pair",
        ),
        param(
            "sum(1e200,1e308,1e308,-1e308,-1e308)",
            "BigInt",
            "1" + "0" * 200,
            id="reduction-wide-sum-keeps-term-before-overflow",
        ),
        param(
            "1÷(1÷(12000000000000000000÷2))-6000000000000000000",
            "Rational",
            "0",
            id="double-recip-repeating-303",
        ),
        param("mod(1" + "0" * 84 + "1,7)", "int", "4", id="mod-literal-literal-past-int64"),
        param(
            "sin(1" + "0" * 84 + "1)",
            "BigReal",
            "0.956377503043158",
            id="sin-literal-literal-past-int64",
        ),
        param("mod(3^{200}*3,7)", "int", "6", id="bigint-mod-of-a-product-past-bigreal"),
        param("mod(100!*7+3,7)", "int", "3", id="bigint-mod-of-a-factorial-sum"),
        param(
            "mod(2^{150}*2^{150},999999937)", "int", "868378523", id="bigint-mod-of-a-power-product"
        ),
        param("gcd(3^{100}*3^{100},6)", "int", "3", id="bigint-gcd-of-a-power-product"),
        param(
            "intdiv(3^{200}*3,3)",
            "BigInt",
            "265613988875874769338781322035779626829233452653394495974574961739092490901302182994384699044001",
            id="bigint-intdiv-past-bigreal-digits",
        ),
        param("3^{200}/3^{199}", "int", "3", id="bigint-quotient-of-powers-narrows"),
        param("1e16", "int", "10000000000000000", id="literal-1e16-is-an-integer"),
        param("1e16+1", "Rational", "10000000000000001", id="literal-1e16-plus-one-stays-exact"),
        param("1e20", "BigInt", "100000000000000000000", id="literal-1e20-is-a-bigint"),
        param("1.5e19", "BigInt", "15000000000000000000", id="literal-dotted-whole-past-int64"),
        param(
            "10000000000000000000.0",
            "BigInt",
            "10000000000000000000",
            id="literal-point-zero-past-int64",
        ),
        param("floor(1e20)", "BigInt", "100000000000000000000", id="floor-of-a-bigint-literal"),
        param(
            "9223372036854775807+1",
            "BigInt",
            "9223372036854775808",
            id="int64-max-plus-one-is-a-bigint",
        ),
        param("2^{64}", "BigInt", "18446744073709551616", id="power-past-int64-is-a-bigint"),
        param(
            "100!",
            "BigInt",
            "93326215443944152681699238856266700490715968264381621468592963895217599993229915608941463976156518286253697920827223758251185210916864000000000000000000000000",
            id="factorial-100-is-exact",
        ),
        param(
            "123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890*10+1",
            "BigInt",
            "1234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901",
            id="ninety-digit-literal-times-ten-plus-one",
        ),
        param(
            "100!/3",
            "BigInt",
            "31108738481314717560566412952088900163571989421460540489530987965072533331076638536313821325385506095417899306942407919417061736972288000000000000000000000000",
            id="factorial-over-a-divisor-is-exact",
        ),
        param(
            "8^{100/3}",
            "BigInt",
            "1267650600228229401496703205376",
            id="exact-fractional-power-past-int64",
        ),
        param("log(1e20)", "int", "20", id="log-of-a-bigint-literal-is-exact"),
        param("mod(2^{150}*2^{150},1e1)", "int", "6", id="mod-of-a-power-product-by-1e1"),
        param("mod(-2^{64},7)", "int", "-2", id="mod-of-a-negative-bigint"),
        param("intdiv(-2^{64},3)", "int", "-6148914691236517205", id="intdiv-of-a-negative-bigint"),
        param(
            "-9223372036854775808", "int", "-9223372036854775808", id="int64-min-literal-is-an-int"
        ),
        param("1^{10^{30}}", "int", "1", id="one-to-a-bigint-power"),
        param(
            "\\sum_{n=1}^{1e16} n",
            "BigInt",
            "50000000000000005000000000000000",
            id="sum-to-a-1e16-literal",
        ),
        param(
            "\\sum_{n=1}^{10000000000000000000} n",
            "BigInt",
            "50000000000000000005000000000000000000",
            id="sum-to-a-literal-past-int64",
        ),
        param(
            "\\sum_{n=1}^{1.5e19} n",
            "BigInt",
            "112500000000000000007500000000000000000",
            id="sum-to-a-dotted-literal-past-int64",
        ),
        param("10^{4000}", "BigInt", "1" + "0" * 4000, id="power-of-ten-within-the-bound"),
        param(
            "sin(1e20)", "BigReal", "-0.6452512852657808", id="sin-of-a-bigint-literal-is-bigreal"
        ),
        param("1.5e3", "Rational", "1500", id="literal-dotted-within-int64-stays-rational"),
        param("1e-1", "float", 0.1, id="literal-negative-exponent-is-a-double"),
        param(
            "\\sum_{n=0}^{9} e^{-10^{19}*n}",
            "BigReal",
            "1",
            id="closed-geometric-exponent-past-int64",
        ),
        param("\\sum_{n=1}^{10^{13}} ln(1)*n", "float", 0.0, id="closed-sum-zero-double-first"),
        param("\\sum_{n=1}^{10^{13}} n*ln(1)", "float", 0.0, id="closed-sum-zero-double-last"),
        param(
            "\\sum_{n=1}^{10^{13}} ln(1)*n/sqrt(3)", "float", 0.0, id="closed-sum-zero-double-over"
        ),
        param(
            "\\sum_{n=1}^{3} ln(1)/((1e-1*n-3e-1)*(1e-1*n-4*1e-1)*(1e-1*n-7e-1))",
            "float",
            0.0,
            id="closed-sum-zero-double-over-a-divisor-rounded-to-zero",
        ),
        param(
            "\\sum_{n=10^{20}}^{10^{20}+2} sin(√(2)/10^{15}*n)",
            "BigReal",
            "-1.6406994386",
            id="closed-trig-small-double-slope-past-int64",
        ),
        param(
            "\\sum_{n=10^{309}}^{10^{309}+2} sin((√2)*1e-305*n)",
            "BigReal",
            "-2.902008547088813",
            id="closed-trig-limit-past-a-double",
        ),
        param(
            "\\sum_{n=1}^{2} (\\sum_{n=1}^{3} sin(\\sum_{m=1}^{n} 1))",
            "float",
            3.7837768393868907,
            id="closed-trig-inner-sum-up-to-the-outer-variable",
        ),
        param(
            "\\sum_{n=1}^{2} (\\sum_{n=1}^{3} sin(\\sum_{m=n}^{5} 1))",
            "float",
            -3.149213523822399,
            id="closed-trig-inner-sum-from-the-outer-variable",
        ),
        param(
            "\\sum_{n=1}^{2} (\\sum_{n=1}^{3} sin(\\sum_{m=1}^{3} tan(n)))",
            "float",
            -3.3650255024512545,
            id="closed-trig-inner-sum-of-a-tangent-of-the-outer-variable",
        ),
        param(
            "\\sum_{n=1}^{2} (\\sum_{n=1}^{3} sin(max(tan(n),0)))",
            "float",
            1.9998207480104073,
            id="closed-trig-inner-call-of-a-tangent-of-the-outer-variable",
        ),
        param(
            "\\sum_{n=1}^{14000000000000} cos(2*π/7*n^{5})",
            "Rational",
            "0",
            id="closed-periodic-fifth-powers-are-zero",
        ),
        param(
            "\\sum_{n=1}^{14000000000000} cos(2*π/7*n^{5}+1)",
            "BigReal",
            "0",
            id="closed-periodic-zero-with-a-rounded-phase",
        ),
        param(
            "\\sum_{n=1}^{7000000} cos(2*π/7*n^{5}+π/180)",
            "Rational",
            "0",
            id="closed-periodic-zero-with-an-exact-phase",
        ),
        param(
            "\\sum_{n=1}^{7000000} cos(2*π/7*n^{5}+π/658812288346769700)",
            "BigReal",
            "0",
            id="closed-periodic-zero-of-an-order-near-int64",
        ),
        param(
            "\\sum_{n=1}^{18000000} sin(2*π/9*n^{4}+2*π/9*n)",
            "Rational",
            "0",
            id="closed-periodic-zero-of-a-prime-power",
        ),
        param(
            "\\sum_{n=1}^{15000000} cos(2*π/15*n^{7})",
            "Rational",
            "0",
            id="closed-periodic-zero-of-two-primes",
        ),
        param(
            "\\sum_{n=1}^{9000000} cos(2*π/9*n^{3})",
            "BigReal",
            "7596266.658713868",
            id="closed-periodic-not-zero",
        ),
        param(
            "\\sum_{n=1}^{9000000} cos(2*π/9*n^{3}+500000001*π/1000000000)",
            "BigReal",
            "-0.02386437552972457",
            id="closed-periodic-tiny-and-not-zero",
        ),
        param(
            "\\sum_{n=1}^{14000000} cos(-2*π/7*n^{5})",
            "Rational",
            "0",
            id="closed-periodic-zero-of-a-falling-angle",
        ),
        param(
            "\\sum_{n=1}^{2} cos(3*π*n/5-2*π/5)",
            "Rational",
            "0",
            id="closed-periodic-opposites-in-the-tail",
        ),
        param(
            "cos(π*sin(√(2)))",
            "float",
            -0.9992614888205259,
            id="half-turns-of-a-sine-of-a-root",
        ),
        param(
            "\\sum_{n=10^{400}}^{10^{400}+3} sin(π*n+1)",
            "BigReal",
            "0",
            id="closed-trig-limits-past-double",
        ),
        param("\\sum_{n=1}^{3} (tan(n)*2))", "float", -1.5403573633617889, id="loop-stray-close"),
        param("\\sum_{n=1}^{5} (-1)^{n}", "Rational", "-1", id="closed-geometric-ratio-minus-one"),
        param(
            "\\sum_{n=1}^{5} (1+1/10^{65})^{n}",
            "BigReal",
            "5",
            id="closed-geometric-ratio-65-digits-from-one",
        ),
        param(
            "\\sum_{n=1}^{5} (1+1/10^{80})^{n}",
            "BigReal",
            "5",
            id="closed-geometric-ratio-80-digits-from-one",
        ),
        param(
            "\\sum_{n=1}^{3} (1+3^{-130})^{n}",
            "BigReal",
            "3",
            id="closed-geometric-ratio-a-power-from-one",
        ),
        param(
            "\\sum_{n=1}^{10^{65}} (1+1/10^{65})^{n}",
            "BigReal",
            "1.718281828459045e+65",
            id="closed-geometric-ratio-from-one-to-its-inverse",
        ),
        param(
            "\\sum_{n=1}^{10^{65}} (-1-1/10^{65})^{n}",
            "BigReal",
            "0.8591409142295226",
            id="closed-geometric-ratio-from-minus-one-to-its-inverse",
        ),
        param(
            "\\sum_{n=1}^{10^{20}} sin((√2)*n)",
            "BigReal",
            "-0.1836802780966876",
            id="closed-trig-irrational-slope-past-int64",
        ),
        param(
            "\\sum_{n=1}^{10^{16}} (1+1/10^{16})^{n}*e^{-n/10^{16}}",
            "BigReal",
            "1e+16",
            id="closed-geometric-ratio-that-nearly-cancels",
        ),
        param(
            "\\sum_{n=1}^{4} (√(-2)+n)^{2}",
            "complex",
            (22.0, 28.2842712474619),
            id="brute-sum-variable-after-complex-constant",
        ),
        param(
            "\\sum_{n=1}^{3} tan(\\sum_{m=1}^{3} sin(m*n))",
            "float",
            -2.8533258166755537,
            id="brute-sum-sine-of-inner-variable-under-tan",
        ),
        param("\\sum_{n=1}^{4} (-π)^{n/3}", "float", 2.13999597043020, id="geo-real-root-ratio"),
        param(
            "\\sum_{n=1}^{4} (-π)^{2*n+1/3}",
            "float",
            -15461.9878717550,
            id="geo-real-root-coefficient",
        ),
        param(
            "\\sum_{n=1}^{3} (n*(√(2)+√(3))%+tan(n))",
            "float",
            -0.5814028194843763,
            id="loop-constant-under-a-percent",
        ),
        param(
            "\\sum_{a=1}^{3} \\sum_{b=1}^{3} (b*√(a)+tan(b))",
            "float",
            22.56705017460915,
            id="loop-constant-of-the-outer-variable",
        ),
        param(
            "\\sum_{n=1}^{1e20*1.5} 1",
            "BigInt",
            "150000000000000000000",
            id="sum-limit-a-whole-bigreal",
        ),
        param(
            "\\sum_{n=1}^{(√(10^{25}))^{2}} 1",
            "BigInt",
            "10000000000000000000000000",
            id="sum-limit-a-squared-root",
        ),
        param(
            "\\sum_{n=-(√(10^{25}))^{2}}^{-(√(10^{25}))^{2}+1} n",
            "BigInt",
            "-19999999999999999999999999",
            id="sum-limit-a-whole-bigreal-below-zero",
        ),
        param("\\sum_{n=1}^{(√2)^{2}} 1", "Rational", "2", id="sum-limit-a-small-squared-root"),
        param("\\sum_{n=1}^{floor(√(10))} n", "Rational", "6", id="sum-limit-the-floor-of-a-root"),
        param(
            "\\sum_{n=1}^{(√(1e401))^{2}/1e400} 1",
            "Rational",
            "10",
            id="sum-limit-whole-once-rounded",
        ),
        param("\\sum_{n=1}^{5} e^{n}/e^{n}", "float", 5.0, id="closed-geometric-of-e-over-itself"),
        param(
            "\\sum_{n=1}^{10} 2^{n}*e^{-n*ln(2)}",
            "float",
            10.0,
            id="closed-geometric-powers-that-cancel",
        ),
        param("\\sum_{n=1}^{3} n*ln(2", "float", 4.1588830833596715, id="closed-sum-unclosed-call"),
        param("\\sum_{n=1}^{3} (2+ln(3", "float", 9.29583686600433, id="closed-sum-unclosed-paren"),
        param("\\sum_{n=1}^{3} (n*2))", "Rational", "12", id="closed-sum-stray-close"),
        param(
            "\\sum_{n=1}^{3} sin(n*√(2", "float", 0.4041554338768442, id="closed-trig-unclosed-root"
        ),
        param(
            "\\sum_{n=1}^{3} n*√(2))",
            "float",
            8.485281374238571,
            id="closed-sum-stray-close-after-a-constant",
        ),
        param(
            "\\prod_{n=1}^{3} n*ln(2", "float", 1.9981479119335765, id="closed-prod-unclosed-call"
        ),
        param(
            "\\prod_{n=1}^{3} ln(2))", "float", 0.33302465198892944, id="closed-prod-stray-close"
        ),
        param(
            "\\sum_{n=1}^{3} sin(\\sum_{m=1}^{3} n^{m})",
            "float",
            2.0955227500388256,
            id="trig-angle-an-inner-sum-of-powers",
        ),
    ],
)
def test_native_eval_golden(expr: str, expected_type: str, expected_value: object) -> None:
    if expected_type == "float":
        out = _eval(expr)
        if isinstance(out, calc_native.Rational):
            assert float(out.to_double()) == pytest.approx(expected_value)
        else:
            assert isinstance(out, (int, float))
            assert float(out) == pytest.approx(expected_value)
        return

    if expected_type == "complex":
        out = _eval(expr)
        assert isinstance(out, complex)
        assert isinstance(expected_value, tuple)
        real, imag = out.real, out.imag
        exp_real, exp_imag = expected_value
        assert real == pytest.approx(exp_real)
        assert imag == pytest.approx(exp_imag)
        return

    if expected_type in ("List", "Point"):
        assert isinstance(expected_value, (list, tuple))
        out = _eval(expr)
        assert isinstance(out, calc_native.Collection)
        kind = (
            calc_native.Collection.Kind.List
            if expected_type == "List"
            else calc_native.Collection.Kind.Point
        )
        assert out.kind == kind
        assert len(out) == len(expected_value)
        for actual, expected in zip(out, expected_value):
            if isinstance(expected, tuple):
                # Nested Point item inside a List of Points.
                assert isinstance(actual, calc_native.Collection)
                assert actual.kind == calc_native.Collection.Kind.Point
                assert list(actual) == list(expected)
            else:
                assert actual == expected
        return

    out = _eval(expr)
    assert type(out).__name__ == expected_type
    assert isinstance(expected_value, str)
    if expected_type in ("BigReal", "BigComplex"):
        # A wide value is pinned by the part of it that matters, and always by its sign.
        assert expected_value in str(out)
        assert str(out).startswith("-") == expected_value.startswith("-")
    else:
        assert str(out) == expected_value


@pytest.mark.parametrize(
    ("expr", "expected_msg_substr"),
    [
        param("()", None, id="empty-point"),
        param("(1, 2, 3, 4)", None, id="point-arity-too-many"),
        param("[1, ]", None, id="empty-element-in-list"),
        param("[[1,2], 3]", "List of List", id="nested-list-in-list-arity2"),
        param("[[1,2]]", "List of List", id="singleton-list-in-list"),
        param("[[1,2],[3,4]]", "List of List", id="list-of-lists-multi"),
        param("[(1,2), (3,4,5)]", None, id="list-of-points-mixed-arity"),
        param("[1, (2,3)]", "mix scalars and points", id="list-mixed-scalar-then-point"),
        param("[(1,2), 3]", "mix scalars and points", id="list-mixed-point-then-scalar"),
        param("5 + [1, 2]", None, id="scalar-plus-collection-undefined"),
        param("((1,2),(3,4))", "Point item cannot be a collection", id="point-of-points-multi"),
        param("(1, [2,3])", "Point item cannot be a collection", id="point-with-list-item"),
        # The log inverse walks the logarithm before answering and throws away the value, so an
        # operand the logarithm rejects still raises here instead of short-circuiting to it.
        param("e^{ln(0)}", "Math Error", id="log-inverse-keeps-ln-of-zero-error"),
        param("mod(2^{3},[1,2])", "not defined for a list or point", id="mod-power-by-list"),
        param("mod(2.5^{3},[1,2])", "not defined for a list or point", id="mod-value-by-list"),
        param("mod(2^{3},)", "empty element", id="mod-power-by-empty"),
        param("mod(2^{3})", "takes 2 arguments", id="mod-power-alone"),
        param("mod(2^{300},i)", "unsupported operand type for mod", id="mod-power-by-complex"),
        param("mod(10^{72}+1,i)", "unsupported operand type for mod", id="mod-sum-by-complex"),
        param("mod(2^{300},0e0)", "Math error", id="mod-power-by-double-zero"),
        param(
            "e^{ln([1,2])}",
            "not defined for a list or point",
            id="log-inverse-keeps-ln-of-list-error",
        ),
        # ----------------------------
        # a literal past BigReal's exponent range has no value here (#333)
        # ----------------------------
        param(
            "1.5e9999999999999999999999",
            "Invalid expression: Undefined",
            id="dot-literal-exponent-past-int64",
        ),
        param(
            "1e9999999999999999999999",
            "Invalid expression: Undefined",
            id="literal-exponent-past-int64",
        ),
        param(
            "1.5E9999999999999999999999",
            "Invalid expression: Undefined",
            id="dot-literal-capital-exponent-past-int64",
        ),
        param(
            "1.5e9223372036854775808",
            "Invalid expression: Undefined",
            id="dot-literal-exponent-int64-max-plus-one",
        ),
        param(
            "15e9223372036854775807",
            "Invalid expression: Undefined",
            id="literal-digits-push-exponent-past-int64",
        ),
        param(
            "1e1000000000000000000",
            "Invalid expression: Undefined",
            id="literal-exponent-past-bigreal-in-int64",
        ),
        param(
            "1e288230376151711745",
            "Invalid expression: Undefined",
            id="literal-past-bigreal-max-exponent",
        ),
        param(
            "1.5e9999999999999999999999i",
            "Invalid expression: Undefined",
            id="imaginary-literal-exponent-past-int64",
        ),
        param(
            "2·1.5e9999999999999999999999",
            "Invalid expression: Undefined",
            id="dot-literal-exponent-past-int64-in-product",
        ),
        # ----------------------------
        # Variable assignment errors
        # ----------------------------
        param("2 = 5", None, id="assign-non-variable-lhs"),
        param("e = 1", None, id="assign-reserved-name"),
        param("mean(B)", None, id="undefined-variable-reference"),
        param("log_{1}8", None, id="log-base-one-raises"),
        # The base also self-matches log_of_power's exponent structurally (1^{5}, 0^{2}), so the
        # shortcut must still ask the kernel whether a log in this base exists at all.
        param("log_{1}(1^{5})", None, id="log-of-power-base-one-raises"),
        param("log_{0}(0^{2})", None, id="log-of-power-base-zero-raises"),
        param("log_{2}0", None, id="log-of-zero-raises"),
        param("log_{2}", None, id="log-without-a-value-raises"),
        # A value or base that leaves the reals reaches the complex kernels, where base one
        # divided by ln(1) = 0 (#301).
        param("log_{1}(2i)", "Math error", id="log-base-one-complex-value-raises"),
        param("log_{1}(-π)", "Math error", id="log-base-one-negative-double-raises"),
        param("log_{1}(-10^{400})", "Math error", id="log-base-one-negative-bigreal-raises"),
        param("log_{e^{0}}(-5)", "Math error", id="log-computed-base-one-negative-raises"),
        param("log_{1}(1+0i)", "Math error", id="log-of-complex-one-base-one-raises"),
        param("log_{1+0i}(1)", "Math error", id="log-complex-base-one-of-one-raises"),
        param("log_{1+0i}(5)", "Math error", id="log-complex-base-one-raises"),
        param(
            "log_{2}(2^{[1,2]})",
            "unsupported operand type for pow",
            id="log-of-power-list-exponent-keeps-pow-error",
        ),
        # fold_script claims a script for the operator before it, never for a name, so this
        # is the logarithm of a variable and not a base-two log left without a value.
        param("log y_{2}", "undefined variable y_2", id="log-of-subscripted-variable"),
        # A power of e runs as exp, so its error names exp (#241).
        param("e^{[1, 2]}", "unsupported operand type for exp", id="e-pow-list-names-exp"),
        param("(e)⌄([1, 2])", "unsupported operand type for exp", id="e-root-list-names-exp"),
        param("\\sum_{n=1}^{3} !", "Pop operand", id="closed-sum-factorial-of-nothing"),
        param(
            "\\sum_{n=1}^{3} max(u, 1e99999999999999999999)",
            "undefined variable u",
            id="closed-sum-first-error-in-a-call",
        ),
        param("\\sum_{n=1}^{3} (ln(0)+u)", "Math error", id="closed-sum-first-error-in-a-row"),
        param(
            "(\\sum_{n=1}^{3} ln(1)/(n-5))+n",
            "undefined variable n",
            id="closed-sum-leaves-its-variable-unset",
        ),
        param("\\sum_{n=1}^{3} (ln(0)+u*n)", "Math error", id="closed-sum-first-error-of-two"),
        param("sin(ln(0) + 1e99999999999999999999)", "Math error", id="trig-argument-first-error"),
        param(
            "\\sum_{n=1}^{3} sin(ln(0) + €)",
            "Math error",
            id="trig-argument-error-before-a-stray-sign",
        ),
        param(
            "\\sum_{n=1}^{3} ln(0)^{€}",
            "Math error",
            id="closed-sum-base-error-before-a-stray-sign",
        ),
        param(
            "sin(() + 1e99999999999999999999)", "empty Point", id="trig-argument-empty-point-first"
        ),
        param(
            "\\sum_{n=1}^{3} n*[1,2",
            "unsupported operand type for mul",
            id="closed-sum-unclosed-list",
        ),
        param("(e)⌄(0)", "Math error", id="e-root-zero-degree-math-error"),
        param("(e)⌄(0i)", "Math error", id="e-root-complex-zero-degree-math-error"),
        # A paren of other than one element matches no log base, so the base reports its own error.
        param(
            "(x,2)^{log_{(3,4)}(5)}", "undefined variable x", id="log-inverse-pair-base-own-error"
        ),
        param("()^{log_{(1,2)}(5)}", "empty Point", id="log-inverse-empty-base-own-error"),
    ],
)
def test_collection_eval_errors(expr: str, expected_msg_substr: str | None) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error) as exc_info:
        _eval(expr)
    if expected_msg_substr is not None:
        assert expected_msg_substr in str(exc_info.value)


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        # The BigReal arms of #229, where the result is 1 or 0 to every digit BigReal holds.
        param("tanh(2^{64})", "1", id="tanh-of-power-past-i64"),
        param("cosh(1/10^{400})", "1", id="cosh-of-bigreal-below-double"),
        param("tanh(10^{400})", "1", id="tanh-of-bigreal-past-double"),
        # Big literals reach the BigReal arm, where an exact quotient came out a unit short.
        # The integer extractions read BigReal's internal digits, past the precision it
        # advertises, so an exact quotient used to come out a unit short.
        # Not only after a division: a multiplication chain leaves the same residue.
        param("trunc((1e400/3)*3/1e400)", "1", id="trunc-exact-product"),
        param("floor((1e400/7)*7/1e400)", "1", id="floor-exact-product"),
        param("(-8)^{(1e400/3)*3/1e400}", "-8", id="pow-negative-base-exact-product-exponent"),
        # A result past int64 is exact; str shows 16 digits, so a longer value is checked by a
        # difference.
        param(
            "9223372036854775807/(1/2)-18446744073709551614",
            "0",
            id="div-past-i64-exact",
        ),
        param(
            "(1/3)^{40}*3^{40}",
            "1",
            id="pow-denominator-past-i64-cancels",
        ),
        # A fractional exponent with a rational root takes the whole exponent's path (#263).
        param("27^{-41/3}-3^{-41}", "0", id="pow-exact-root-denominator-past-i64-diff"),
        param("(8/27)^{70/3}-(2/3)^{70}", "0", id="pow-exact-root-fraction-past-i64-diff"),
        param("(9/4)^{81/2}-(3/2)^{81}", "0", id="pow-exact-root-fraction-numerator-past-i64-diff"),
        param("⏨(-23)*⏨23", "1", id="pow10-neg-times-pos"),
        param(
            "(1/922337203685477580)%*922337203685477580",
            "0.01",
            id="percent-denominator-past-i64",
        ),
        param("(10^300)⌄(-3)-10^(-100)", "0", id="root-minus-cube-1e300-diff"),
        param("(2*10^300)⌄3", "1.259921049894873e+100", id="root-cube-2e300"),
        param("(3*10^400)⌄7", "1.625613593056498e+57", id="root-seventh-3e400"),
        param(
            "0.1234567890123456789012*10^22-1234567890123456789012",
            "0",
            id="decimal-past-double-digits-diff",
        ),
        param(
            "1.2345678901234E-320",
            "1.2345678901234e-320",
            id="subnormal-uppercase-e-past-subnormal-digits",
        ),
        param(
            "1.2345678901234e-320",
            "1.2345678901234e-320",
            id="subnormal-lowercase-e-past-subnormal-digits",
        ),
        param("e^{-10^{20}}", "0", id="e-neg-huge"),
        # A dividend past 10^72 read from its tokens: a power, a factorial or a literal held whole.
        param("mod(10^{81},7)", "6", id="mod-power-of-ten-past-the-line"),
        param("mod(10^{81},-7)", "6", id="mod-power-past-the-line-negative-divisor"),
        param("mod(2^{300},999999937)", "868378523", id="mod-power-of-two-past-the-line"),
        param("mod(-(2^{300}),999999937)", "-868378523", id="mod-negated-power-past-the-line"),
        param("mod((-2)^{301},999999937)", "-736757109", id="mod-negative-base-odd-power"),
        param("mod(8^{4000/3},3)", "1", id="mod-power-at-a-root-exponent"),
        param("mod(10^{1000000},7)", "4", id="mod-power-past-bit-bound"),
        param("mod(-(10^{1000000}),7)", "-4", id="mod-negated-power-past-bit-bound"),
        param("mod(2^{1000000},2.5)", "1", id="mod-power-past-bit-bound-by-fraction"),
        param("mod(100!,101)", "100", id="mod-factorial-past-the-line"),
        param("mod(2^{300},1/3)", "0", id="mod-power-by-fraction"),
        param("mod(2^{300},2.5)", "1", id="mod-power-by-decimal"),
        param("mod(10^{72},7)", "1", id="mod-power-at-the-line"),
        param("\\sum_{n=1}^{3} mod(10^{n+80},7)", "15", id="mod-power-in-an-iterated-body"),
        param("mod(10^{71},1/10)", "0", id="mod-exact-quotient-past-the-line"),
        param("mod(1,1e-400)", "0", id="mod-exact-quotient-of-literals-past-the-line"),
        param("mod(2^{300},2e0)", "0", id="mod-power-by-whole-double"),
        param(
            "mod(2^{300},3^{100})-246601654656616169594743387163586554207851467166",
            "0",
            id="mod-power-by-power-diff",
        ),
        param("mod(1e-400,7)", "1e-400", id="mod-literal-under-one-keeps-bigreal"),
        param("\\sum_{n=5}^{9} ln(1)^{n-3}*2^{n}", "0", id="closed-geo-zero-double-base"),
        param("\\sum_{n=1}^{3} (1e200*1e-200)^{n}", "3", id="closed-geo-bigreal-ratio-of-one"),
        param("\\sum_{n=1}^{3} (0*1e-400)*2^{n}", "0", id="closed-geo-zero-bigreal-coefficient"),
    ],
)
def test_bigreal_exact_results(expr: str, expected: str) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    assert Decimal(str(out)) == Decimal(expected)


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("\\sum_{n=1}^{1000} π^{n}", "2.07150362884166434508e497", id="past-the-top"),
        param("\\sum_{n=1000}^{1005} π^{-n}", "1.03773947814146504001e-497", id="past-the-bottom"),
        param(
            "\\sum_{n=1}^{3} sqrt(2)*cos(n+sqrt(2)+10^{20})",
            "-2.67611243638596052628",
            id="trig-phase-sum-past-double-digits",
        ),
        param(
            "\\sum_{n=1}^{3} sqrt(2)*cos((sqrt(2)+10^{20})*n)",
            "0.513770266015144882158",
            id="trig-slope-sum-past-double-digits",
        ),
        param(
            "\\sum_{n=1}^{3} n*1e-200^{-2}",
            "6.0e+400",
            id="divisor-under-the-bottom",
        ),
        param(
            "\\sum_{n=1}^{3} π^{n}/3.141592653589793^{n}",
            "3.000000000000000455430101",
            id="closed-geo-double-ratio-of-one",
        ),
        param(
            "\\sum_{n=1}^{10^{21}} e^{n/10^{18}}",
            "1.970071114017046994873914909251846622e+452",
            id="closed-geometric-ratio-that-rounds-to-one",
        ),
        param(
            "\\sum_{n=1}^{3} (sqrt(2)*1e308*sqrt(3)^{n}+sqrt(3)*1e308*sqrt(3)^{n})",
            "3.12367520809586294198e+309",
            id="geometric-terms-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{4} sqrt(2)*sin(e*n+10^{20})",
            "0.203384852855502163348",
            id="trig-sin-phase-past-double-digits",
        ),
        param(
            "\\sum_{n=1}^{3} n*(1e-200*1e-200)",
            "6.0e-400",
            id="product-under-the-bottom",
        ),
        param(
            "\\sum_{n=1}^{3} n/(sqrt(2)*1e-200)/1e-200",
            "4.24264068711928514641e+400",
            id="quotient-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{3} e^{700}*n*π^{10}",
            "5.698851096815336126e+309",
            id="symbols-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{3} (sqrt(2)*1e308*n+sqrt(3)*1e308*n)",
            "1.8877586219651834054e+309",
            id="terms-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{3} π^{n-700}",
            "4.3522539475811090393e-347",
            id="exponent-constant-under-the-bottom",
        ),
        param(
            "\\sum_{n=1}^{3} π^{-650*n}",
            "7.1216848093692703519e-324",
            id="ratio-under-the-bottom",
        ),
        param(
            "\\sum_{n=1}^{4} (1e200)^{n-3}*(sqrt(2)*1e200)^{n}",
            "4.0e+1000",
            id="ratio-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{3} sqrt(2)*1.2e308*π*sqrt(3)^{n}",
            "5.29318136860318044409e+309",
            id="coefficient-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{3} 1e200/10^{-200}*sin(sqrt(2)*n)",
            "4.04155433876844590127e+399",
            id="trig-coefficient-past-the-top",
        ),
        param(
            "\\sum_{n=1}^{4} sqrt(2)*cos(e*n+10^{20})",
            "-1.06423017524771861501",
            id="trig-phase-past-double-digits",
        ),
        param(
            "\\sum_{n=1}^{4} cos(sqrt(2)*sqrt(2)*π*n+10^{20}+1)",
            "3.82294082238415463074",
            id="trig-whole-turn-phase-past-double-digits",
        ),
        param(
            "\\sum_{n=1}^{3} sqrt(2)*sin(sqrt(2)*1e20*n)",
            "-3.468998795013589987883",
            id="trig-slope-past-double-digits",
        ),
        param(
            "\\sum_{n=10^{20}}^{10^{20}+2} sin(√(3+10^{-40})*n+10^{10})",
            "-0.677282914043722016403",
            id="trig-bigreal-slope-past-int64",
        ),
    ],
)
def test_geometric_sum_past_double(expr: str, expected: str) -> None:
    """The ratio is a double, so its rounding, once per term, is all the sum may lose."""
    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    assert abs(Decimal(str(out)) / Decimal(expected) - 1) <= Decimal("1.2e-13")


# An exact BigReal quotient is exact in every digit BigReal holds, not only the 50 it shows:
# Boost divides as a * (1/b) and left the quotient under itself (#288).
@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("7^{30}/(2*7^{29})", "3.5", id="div-exact-half"),
        param("\\prod_{n=1}^{2500} 1e4000", "1e10000000", id="closed-prod-bigint-constant"),
        param("3^{41}/(2*3^{39})", "4.5", id="div-exact-half-9"),
        param("ln((7^{30}/(2*7^{29}))/3.5)", "0", id="div-exact-ln-half"),
        param("intdiv(3^{40}/(3^{39}+12),1)", "2", id="div-near-intdiv-under"),
        param("intdiv((3^{40}+12)/3^{39},1)", "3", id="div-near-intdiv-over"),
        param("((3+10^{-60})*7)/7", "3." + "0" * 59 + "1", id="div-exact-past-promised-digits"),
        param("mod(((3+10^{-60})*7)/7,1)", "1e-60", id="div-exact-mod-past-promised-digits"),
        param("3^{40}*3^{-39}", "3", id="fraction-by-bigreal"),
        param("(3^{40}*3^{-39})!", "6", id="fraction-by-bigreal-factorial"),
        param("ln((3^{40}*3^{-39})/3)", "0", id="fraction-by-bigreal-ln"),
        param("mod((1/3)*3^{41},3)", "0", id="fraction-by-bigreal-mod"),
        param("mod((3/7)*(7*10^{60}),3)", "0", id="fraction-by-bigreal-mod-7"),
        param(
            "intdiv((3/7)*(7*10^{20}),1)", "300000000000000000000", id="fraction-by-bigreal-intdiv"
        ),
        param("mod(3^{40}/(3/7),7)", "0", id="bigreal-over-fraction-mod"),
        param("mod((3^{40}*7)/(7/3),3)", "0", id="bigreal-over-fraction-mod-3"),
        param("(10/3)*(3*10^{18})", "10000000000000000000", id="fraction-product-past-int64"),
        param("mod((10/3)*(3*10^{18}),10)", "0", id="fraction-product-past-int64-mod"),
        param("((1/3)^{40}*3^{41})!", "6", id="noise-under-integer-factorial"),
        param("gamma((1/3)^{40}*3^{41})", "2", id="noise-under-integer-gamma"),
        param("intdiv((1/3)^{40}*3^{41},1)", "3", id="noise-under-integer-intdiv"),
        param("mod((1/3)^{40}*3^{41},3)", "0", id="noise-under-integer-mod"),
        param("(1/3)^{40}*3^{41}", "3", id="noise-under-integer-product"),
        param("ln(((1/3)^{40}*3^{41})/3)", "0", id="noise-under-integer-product-ln"),
        param("3^{40}*(5/(2*3^{39}))", "7.5", id="fraction-by-bigreal-not-whole"),
        param("3^{40}/(6/7)", "14183943035566416934.5", id="bigreal-over-fraction-not-whole"),
        # An exact base whose root is rational and whose power is past int64 (#263).
        param("0.25^{-65/2}", "36893488147419103232", id="pow-exact-root-negative-exponent"),
        param(
            "(1/8)^{70/3}",
            "8.470329472543003390683225006796419620513916015625e-22",
            id="pow-exact-root-denominator-past-i64",
        ),
        param(
            "(1/8)⌄(3/70)",
            "8.470329472543003390683225006796419620513916015625e-22",
            id="root-degree-denominator-past-i64",
        ),
        param(
            "\\root{1/8}{3/70}",
            "8.470329472543003390683225006796419620513916015625e-22",
            id="latex-root-degree-denominator-past-i64",
        ),
        param("trunc(10^{60}+1/2)", "1" + "0" * 60, id="trunc-half-past-promised-digits"),
        param("floor(10^{60}+1/2)", "1" + "0" * 60, id="floor-half-past-promised-digits"),
        param("ceil(10^{60}+1/2)", "1" + "0" * 59 + "1", id="ceil-half-past-promised-digits"),
        param("prod(1e-200,1e-200)", "1e-400", id="reduction-past-double-prod-underflow"),
        param(
            "prod(2^{16384},2)",
            "2.37946299071446353017151865325601426152688937419302047494534964246652271636e+4932",
            id="reduction-past-bigint-bound-prod",
        ),
        param(
            "max[2^{62}+1,0.5]", "4611686018427387905", id="reduction-int-past-2-53-beside-double"
        ),
        param(
            "sum[2^{62}+1,0.5]", "4611686018427387905.5", id="reduction-sum-past-2-53-beside-double"
        ),
        param("mean[2^{62}+1,2^{62}+3]", "4611686018427387906", id="reduction-mean-past-2-53"),
        param("median[2^{62}+1,2^{62}+3]", "4611686018427387906", id="reduction-median-past-2-53"),
        param(
            "mean[4611686018427387905,4611686018427387907]",
            "4611686018427387906",
            id="reduction-mean-literals-past-2-53",
        ),
        param("mean(1e308,1e308)", "1e308", id="reduction-past-double-mean"),
        param("var(1e200,-1e200)", "2e400", id="reduction-past-double-var"),
        param("varp(1e200,-1e200)", "1e400", id="reduction-past-double-varp"),
        param("var(1e-200,-1e-200)", "2e-400", id="reduction-past-double-var-underflow"),
        param("mean(5e-324,0)", "2.5e-324", id="reduction-past-double-mean-subnormal"),
        param("median(5e-324,0)", "2.5e-324", id="reduction-past-double-median-subnormal"),
        param(
            "mean(5e-324,5e-324,5e-324,5e-324,5e-324,5e-324,5e-324,5e-324,5e-324,0,0,0,0,0,0,0,0,0,0,0)",
            "2.25e-324",
            id="reduction-past-double-mean-subnormal-items-lifted",
        ),
        param("sum(1e-320,1e-320)", "2e-320", id="reduction-past-double-sum-subnormal"),
        param("mean(1e-320,3e-320)", "2e-320", id="reduction-past-double-mean-subnormal-nonzero"),
        param("sum(1,1e-308,-1)", "1e-308", id="reduction-wide-sum-keeps-small-term"),
        param("sum(1e-308,1,-1,1e-308)", "2e-308", id="reduction-wide-sum-keeps-two-small-terms"),
        param(
            "mean(1,1e-307,-1,0,0,0,0,0,0,0)", "1e-308", id="reduction-wide-mean-keeps-small-term"
        ),
        param("10000000000000000000.5", "10000000000000000000.5", id="literal-fraction-past-int64"),
        param("3^{40}*(1/3)", "4052555153018976267", id="power-times-a-fraction-stays-bigreal"),
        param("1e20+1e-1", "100000000000000000000.1", id="bigint-plus-a-double-is-bigreal"),
        param("10^{5000}", "1e5000", id="power-of-ten-past-the-bound-stays-bigreal"),
        param("1e5000", "1e5000", id="literal-past-the-bound-stays-bigreal"),
        param("mod(2^{300},2^{100}+1)", str(2**100), id="mod-power-by-bigint-sum"),
        param(
            "\\sum_{n=1}^{3} (√(2))^{n}*e^{-n*10^{19}}", "0", id="closed-geometric-double-by-a-tiny"
        ),
    ],
)
def test_bigreal_exact_held_digits(expr: str, expected: str) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    assert Decimal(calc_native.decimal_text(out, 75)) == Decimal(expected)


# `str` writes 16 digits, so the golden table cannot see the last digit of these (#240).
@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("9007199254740993i", "9007199254740993i", id="int-past-2-53-imaginary-literal"),
        param(
            "-9007199254740993i",
            "-9007199254740993i",
            id="int-past-2-53-negative-imaginary-literal",
        ),
        param(
            "9223372036854775807i",
            "9223372036854775807i",
            id="int64-max-imaginary-literal",
        ),
        param(
            "10^{20}+9007199254740993i",
            "1e+20+9007199254740993i",
            id="bigreal-plus-int-past-2-53-imaginary",
        ),
        param("9007199254740993*i", "9007199254740993i", id="int-past-2-53-times-i"),
        param("i*9007199254740993", "9007199254740993i", id="i-times-int-past-2-53"),
        param("i9007199254740993", "9007199254740993i", id="i-prefix-int-past-2-53"),
        param("9007199254740993+i", "9007199254740993+i", id="int-past-2-53-plus-i"),
        param("-9007199254740993+i", "-9007199254740993+i", id="negative-int-past-2-53-plus-i"),
        param("2^{53}+1+i", "9007199254740993+i", id="power-past-2-53-plus-i"),
        param(
            "(9007199254740993/1)+i", "9007199254740993+i", id="rational-integer-past-2-53-plus-i"
        ),
        param(
            "9223372036854775807+i",
            "9223372036854775807+i",
            id="int64-max-plus-i",
        ),
        param(
            "9007199254740993+0.5i",
            "9007199254740993+0.5i",
            id="int-past-2-53-plus-half-i",
        ),
        param("9007199254740993/i", "-9007199254740993i", id="int-past-2-53-over-i"),
        param("(9007199254740993+i)/i", "1-9007199254740993i", id="int-past-2-53-plus-i-over-i"),
        param("9007199254740993*i*i", "-9007199254740993", id="int-past-2-53-times-i-squared"),
        param("(9007199254740993+i)-9007199254740993", "i", id="int-past-2-53-cancels"),
        param("9007199254740993i-9007199254740992i", "i", id="int-past-2-53-imaginary-difference"),
        param(
            "(9007199254740993+i)^{2}",
            "81129638414606699710187514626048+18014398509481986i",
            id="int-past-2-53-plus-i-squared",
        ),
        param(
            "(9007199254740993+i)*(9007199254740993-i)",
            "8.112963841460669971018751462605e+31",
            id="int-past-2-53-conjugate-product",
        ),
        param("-9223372036854775807-1+i", "-9223372036854775808+i", id="int64-min-plus-i"),
        param("(-9223372036854775807-1)*i", "-9223372036854775808i", id="int64-min-times-i"),
        param("-9223372036854775808+i", "-9223372036854775808+i", id="bigreal-int64-min-plus-i"),
        param(
            "(9007199254740993*10^{20})/10^{20}+i",
            "9007199254740993+i",
            id="bigreal-past-2-53-plus-i",
        ),
        param("3+10^{20}i", "3+1e+20i", id="int-plus-bigreal-imag-303"),
        param("10^{30}+3i", "1e+30+3i", id="bigreal-plus-int-imag-303"),
        param("1/2+9007199254740993i", "0.5+9007199254740993i", id="half-plus-int-past-2-53-303"),
        param(
            "9223372036854775807+0.5i",
            "9223372036854775807+0.5i",
            id="int64-max-plus-half-i-303",
        ),
        param("(-1e400)*(0i)", "0", id="bigcomplex-neg-zero-303"),
        param(
            "mean[2^{62}+1,i]", "2305843009213693952.5+0.5i", id="reduction-int-past-2-53-beside-i"
        ),
        param("2^{64}+i", "18446744073709551616+i", id="bigint-plus-i-is-bigcomplex"),
    ],
)
def test_bigcomplex_exact_held_digits(expr: str, expected: str) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.BigComplex), f"expected BigComplex, got {type(out).__name__}"
    assert calc_native.decimal_text(out, 75) == expected


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("(1024÷9223372036854775808)⁻¹-9007199254740992", "0", id="recip-quotient-303"),
        param("(1÷(2^{63}))-(2^{63})^{-1}", "0", id="pow-neg-one-303"),
        param("(5^{20})^{-2}-(1÷(5^{40}))", "0", id="pow-neg-two-303"),
        param("(2^{63})⌄(-1)-(1÷2^{63})", "0", id="root-neg-one-303"),
        param("((1/2^{40})²)⌄2-(1/2^{40})", "0", id="to-big-rational-root-303"),
        param("var([10^{20},10^{20},10^{20}])", "0", id="var-constant-bigreal-303"),
        param("mean([10^{20},10^{20},10^{20}])-10^{20}", "0", id="mean-constant-bigreal-303"),
        param("1÷(1÷(3*10^{20}))-3*10^{20}", "0", id="double-recip-3e20-303"),
        param("1÷(1÷(7*10^{20}))-7*10^{20}", "0", id="double-recip-7e20-303"),
    ],
)
def test_bigreal_exact_guard_limb_regression(expr: str, expected: str) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    assert calc_native.decimal_text(out, 0) == expected


# A result whose exact value has more digits than BigReal holds is compared within BigReal's
# 73 digits (#275).
@pytest.mark.parametrize(
    ("expr", "exact"),
    [
        param(
            "mean(1e308,1e308,-1e308)",
            str(Context(prec=100).divide(10**308, 3)),
            id="reduction-past-double-mean-thirds",
        ),
        param(
            "std(1e200,-1e200)",
            str(Context(prec=100).sqrt(Decimal("2e400"))),
            id="reduction-past-double-std",
        ),
        param(
            "std(1e-200,-1e-200)",
            str(Context(prec=100).sqrt(Decimal("2e-400"))),
            id="reduction-past-double-std-underflow",
        ),
        param(
            "std(2e-162,-2e-162)",
            str(Context(prec=100).sqrt(Decimal("8e-324"))),
            id="reduction-past-double-std-subnormal-variance",
        ),
        param(
            "100!/101",
            str(Context(prec=100).divide(math.factorial(100), 101)),
            id="factorial-over-a-non-divisor-stays-bigreal",
        ),
    ],
)
def test_bigreal_close_results(expr: str, exact: str) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    # Every digit the value holds, not the 16 str() shows.
    got = Decimal(calc_native.decimal_text(out, 100))
    assert abs(got - Decimal(exact)) <= Decimal(exact) * Decimal("1e-72")


I64_MIN = "(-9223372036854775807-1)"


@dataclass(frozen=True)
class BigExpCase:
    expr: str
    real: str  # python-flint at 80 digits (scripts/probe ref)
    rel: str  # each part within rel of its own size: exp's own error on Boost 1.90, 2026-12-05
    id: str
    imag: str | None = None


# A power or a root of e past double's range runs as exp of its exponent in BigReal or
# BigComplex (#241); the double e raised to it keeps only 13 digits of 50 at e^{1000}.
E_POWER_BIG_CASES = [
    BigExpCase(
        "e^{710}",
        "2.2339947661617110312536444581168100065681228633794641993992257976336943917350551e+308",
        "1e-69",
        "e-pow-710",
    ),
    BigExpCase(
        "e^{1000}",
        "1.9700711140170469938888793522433231253169379853238457899528029913850638507824412e+434",
        "1e-69",
        "e-pow-thousand",
    ),
    BigExpCase(
        "e^{-720}",
        "2.0322308024242931528666337664148122967242281660124598473113335923652513985544070e-313",
        "1e-69",
        "e-pow-minus-720",
    ),
    BigExpCase(
        "e^{-1000}",
        "5.0759588975494567652918094795743369193055992828928373618323938454105405429748192e-435",
        "1e-69",
        "e-pow-minus-thousand",
    ),
    BigExpCase(
        "e^{10^{6}}",
        "3.0332153968020875450864021414181143270839737948134774096061949997862264631864236e+434294",
        "1e-66",
        "e-pow-million",
    ),
    BigExpCase(
        "e^{-10^{6}}",
        "3.2968314780885585789689079691077242085614015066583701596470884898953492503795547e-434295",
        "1e-66",
        "e-pow-minus-million",
    ),
    BigExpCase(
        "e^{-709}",
        "1.2167807506234230655164346703487199784876794014040690733954888673474431721305488e-308",
        "1e-69",
        "e-pow-minus-709",
    ),
    BigExpCase(
        "e^{-744}",
        "7.6719447041799790739497743044218878572103717259492606969182743487599153370248000e-324",
        "1e-69",
        "e-pow-minus-744",
    ),
    BigExpCase(
        "e^{-745.5}",
        "1.7118422504935768395940863126920724774898448399893209905152093745161860336880381e-324",
        "1e-55",
        "e-pow-minus-745-and-a-half",
    ),
    BigExpCase(
        "e^{-746}",
        "1.0382848095158282394250091212797359872242373770088889653979510219576675065395925e-324",
        "1e-69",
        "e-pow-minus-746",
    ),
    BigExpCase(
        "e^{-747}",
        "3.8196363550148033159244628082489802262108248303518209173270832136302749159755804e-325",
        "1e-69",
        "e-pow-minus-747",
    ),
    BigExpCase(
        "e^{10^{7}}",
        "6.5922325346184394895608861310659088446667722661221381641234330770208064826951733e+4342944",
        "1e-65",
        "e-pow-ten-million",
    ),
    BigExpCase(
        "e^{1000}/e^{999}",
        "2.7182818284590452353602874713526624977572470936999595749669676277240766303535476",
        "1e-72",
        "e-pow-over-its-neighbour",
    ),
    BigExpCase(
        "e^{1000+i}",
        "1.0644339656276252802739899672097672288599650922828277795608620704534297008287354e+434",
        "1e-47",
        "e-pow-thousand-plus-i",
        "1.6577576804535142975932931616630133480521428184947625288988245821924739927813439e+434",
    ),
    BigExpCase(
        "e^{710+i}",
        "1.2070325234545280579010704138695477093393466282321360032852621800210836290388736e+308",
        "1e-47",
        "e-pow-710-plus-i",
        "1.8798417759377814520546791003196284361448336562386505096397709320908016771605483e+308",
    ),
    BigExpCase(
        "e^{-1000+i}",
        "2.7425522968378718646423637890625024036535508608609938923387073293190590206782972e-435",
        "1e-47",
        "e-pow-minus-thousand-plus-i",
        "4.2712721323653460341974490179462537044941249772737052375410225345277082095176178e-435",
    ),
    BigExpCase(
        "\\sum_{n=1}^{3} 3^{n}*e^{n/10^{400}}",
        "39",
        "1e-47",
        "closed-geometric-exact-by-nearly-one",
    ),
    BigExpCase(
        "\\sum_{n=1}^{3} e^{n/10^{400}}", "3", "1e-50", "closed-geometric-ratio-of-nearly-one"
    ),
    BigExpCase(
        "\\sum_{n=1}^{3} (-10^{20})^{n}*e^{n}",
        "-20085536923187667740854639093592411394715875392131245970770667.1027404626711008781776886",
        "1e-15",
        "closed-geometric-negative-ratio-past-int64",
    ),
    BigExpCase(
        "\\sum_{n=1}^{20} 3^{n}*e^{n/10^{20}}",
        "5230176600.0000000010198844373000000000996348642585000000065004557435900000003185831322",
        "1e-45",
        "closed-geometric-exact-by-e",
    ),
    BigExpCase("e^{1e-400i}", "1", "1e-50", "e-pow-tiny-imaginary", "1e-400"),
    BigExpCase(
        "e^{9007199254740993i}",
        "0.42879043184470447664087017566880977645653095239907691784994231386719081893410776",
        "1e-50",
        "e-pow-imaginary-past-2-53",
        "-0.90340398801335377162036598970948720509000831209676358043466562923472404573675214",
    ),
    BigExpCase(
        "(e)⌄(1/1000)",
        "1.9700711140170469938888793522433231253169379853238457899528029913850638507824412e+434",
        "1e-69",
        "e-root-thousandth",
    ),
    BigExpCase(
        "(e)⌄(2^{70})",
        "1.0000000000000000000008470329472543003390686812330865091152215481776218781733008",
        "1e-71",
        "e-root-2-70",
    ),
    BigExpCase(
        f"(e)⌄({I64_MIN})",
        "0.99999999999999999989157978275144955660513219166711726639705314543129356808549523",
        "1e-77",
        "e-root-i64-min",
    ),
]


def _split_bigcomplex_text(text: str) -> tuple[Decimal, Decimal]:
    body = text.removesuffix("i")
    # the sign between the parts, not one that starts the text or an exponent
    for k in range(len(body) - 1, 0, -1):
        if body[k] in "+-" and body[k - 1] != "e":
            return Decimal(body[:k]), Decimal(body[k:])
    raise AssertionError(f"no real and imaginary part in {text}")


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in E_POWER_BIG_CASES])
def test_e_power_big_accuracy(case: BigExpCase) -> None:
    out = _eval(case.expr)
    # e^{10^{7}} has a decimal exponent past the default context's
    with localcontext(Context(prec=100, Emax=MAX_EMAX, Emin=MIN_EMIN)):
        if case.imag is None:
            assert isinstance(out, calc_native.BigReal), type(out).__name__
            parts = [(Decimal(calc_native.decimal_text(out, 100)), Decimal(case.real))]
        else:
            assert isinstance(out, calc_native.BigComplex), type(out).__name__
            real, imag = _split_bigcomplex_text(calc_native.decimal_text(out, 100))
            parts = [(real, Decimal(case.real)), (imag, Decimal(case.imag))]
        for got, want in parts:
            assert abs(got - want) <= abs(want) * Decimal(case.rel), (got, want)


# Near an integer and not one: a double loses the 12 (3^{39}+12 is 3^{39} in double), and the
# exact BigReal quotient must not take the integer either (#288). The result line is FLINT's
# value at the 20 digits it shows; the held digits stay off the integer.
@pytest.mark.parametrize(
    ("expr", "shown"),
    [
        param("3^{40}/(3^{39}-12)", "3.0000000000000000089", id="div-near-3-under-divisor"),
        param("3^{40}/(3^{39}+12)", "2.9999999999999999911", id="div-near-3-over-divisor"),
        param("(3^{40}+12)/3^{39}", "3.0000000000000000030", id="div-near-3-over-dividend"),
        param("(3^{40}-12)/3^{39}", "2.9999999999999999970", id="div-near-3-under-dividend"),
        param("(2*3^{40}+12)/3^{39}", "6.0000000000000000030", id="div-near-6"),
        param("3^{40}/(3^{39}-3)", "3.0000000000000000022", id="div-near-3-by-3"),
        param("11^{20}/(11^{19}+12)", "10.999999999999999998", id="div-near-11"),
        param("7^{30}/(7^{29}-12)", "7.0000000000000000000", id="div-near-7"),
        param("(2*10^{60}+1)/2", "1.0000000000000000000e+60", id="div-half-past-promised-digits"),
        param("ln((3^{40}/(3^{39}+12))/3)", "-2.9610948023891852649e-18", id="div-near-ln-3"),
        param("ln((7^{30}/(7^{29}-12))/7)", "3.7268171524384967118e-24", id="div-near-ln-7"),
        param("((3^{40}/(3^{39}+12))/3)^{10^{18}}", "0.051762216741947073031", id="div-near-power"),
        param("(3^{40}/(3^{39}-12))!", "6.0000000000000000670", id="div-near-factorial-over"),
        param("((3^{40}+12)/3^{39})!", "6.0000000000000000223", id="div-near-factorial-dividend"),
        param("gamma(3^{40}/(3^{39}+12))", "1.9999999999999999836", id="div-near-gamma"),
        param("mod((3^{40}+12)/3^{39},3)", "2.9610948023891852693e-18", id="div-near-mod-over"),
        param("mod(3^{40}/(3^{39}+12),3)", "2.9999999999999999911", id="div-near-mod-under"),
        param("mod((2*10^{60}+1)/2,1)", "0.50000000000000000000", id="div-half-mod"),
        param(
            "mod(1/3,1/9223372036854775807)",
            "3.6140072416183481138e-20",
            id="mod-remainder-past-i64-retries",
        ),
        param(
            "mod(1/4000000007,1/4000000009)",
            "1.2499999950000000151e-19",
            id="mod-remainder-past-i64-denominator",
        ),
        param("(1/3)^{40}*(3^{41}+12)", "3.0000000000000000010", id="product-near-3"),
    ],
)
def test_bigreal_kept_off_the_integer(expr: str, shown: str) -> None:
    from tcalc.ui.controller.utils import format_result

    out = _eval(expr)
    assert isinstance(out, calc_native.BigReal), f"expected BigReal, got {type(out).__name__}"
    held = Decimal(calc_native.decimal_text(out, 75))
    assert held != held.to_integral_value()
    assert Decimal(format_result(out)) == Decimal(shown)


# The golden table compares a collection's items with `==`, which a BigReal item has no
# overload for; the result line's text reads every item of a list or a point.
@pytest.mark.parametrize(
    ("expr", "written"),
    [
        param("mean(1,2,4)", "2.333333333333333", id="reduction-guard-mean-rounded"),
        param(
            "mean(9007199254740993,9007199254740993)",
            "9007199254740993",
            id="reduction-guard-mean-past-2-53-keeps-digits",
        ),
        param(
            "median(9223372036854775807,9223372036854775805)",
            "9223372036854775806",
            id="reduction-guard-median-near-int64-max-keeps-digits",
        ),
        param("[1e400,0.1i]", "[1e+400, 0.1i]", id="list-bigint-beside-complex"),
        param(
            "[9007199254740993,i]", "[9007199254740993, i]", id="list-int-past-2-53-beside-complex"
        ),
        param("[0.1,1e400]", "[0.1, 1e+400]", id="list-double-beside-bigreal"),
        param("(1e400,0.1)", "(1e+400, 0.1)", id="point-double-beside-bigreal"),
        param("sum((1e308,1),(1e308,1))", "(2e308, 2)", id="sum-point-past-double-max"),
        param("prod((1e200,2),(1e200,3))", "(1e400, 6)", id="prod-point-past-double-max"),
        param("mean((1e308,1),(1e308,1))", "(1e+308, 1)", id="mean-point-past-double-max"),
        param("mean((5e-324,1),(0,1))", "(2.5e-324, 1)", id="mean-point-part-underflow"),
        param(
            "sum((9223372036854775807,1),(1,1))",
            "(9223372036854775808, 2)",
            id="sum-int64-point-past-max",
        ),
        param(
            "varp((9007199254740993,1),(9007199254740995,2),(9007199254740997,2))",
            "(2.666666666666667, 0.2222222222222222)",
            id="varp-int64-point-past-2-53",
        ),
    ],
)
def test_reduction_result_text(expr: str, written: str) -> None:
    from tcalc.ui.controller.utils import format_result

    assert format_result(_eval(expr)) == written


@pytest.mark.parametrize(
    "expr", [param("100!", id="factorial-100"), param("10^{20}", id="power-of-ten-past-int64")]
)
def test_bigint_result_text_reads_back(expr: str) -> None:
    """The text written into the expression evaluates to the same integer."""
    from tcalc.ui.controller.utils import format_result

    out = _eval(expr)
    assert isinstance(out, calc_native.BigInt)
    back = _eval(format_result(out))
    assert isinstance(back, calc_native.BigInt)
    assert str(back) == str(out)


@dataclass(frozen=True)
class RootCase:
    expr: str
    expected: float | complex  # each part mpmath rounded to double; a zero part is +0
    ulps: int  # 0 where the kernel is correctly rounded, else 1
    id: str
    rel: float = 0.0  # 0: within ulps; else each part within rel of its own size


# Not in the golden table: its pytest.approx accepts a result several ulps off.
ROOT_CASES = [
    RootCase("(1e-300)⌄3", 1e-100, 0, "root-cube-1e-minus-300"),
    RootCase("9223372036854775807⌄3", 2097152.0, 0, "root-cube-i64-max"),
    RootCase("123456789⌄9", 7.926057519414248, 0, "root-ninth-123456789"),
    RootCase("109889063671⌄3", 4789.80858033901, 0, "root-integer-degree-correctly-rounded"),
    RootCase(
        "(2491763619252117747/5395514989418479)⌄3",
        7.729617067401427,
        1,
        "root-integer-degree-quotient-not-a-double",
    ),
    RootCase("(1/2)⌄3", 0.7937005259840998, 1, "root-fraction-base-half"),
    RootCase("(-1/3)⌄3", -0.6933612743506347, 1, "root-fraction-base-negative-odd"),
    RootCase("(5/7)⌄5", 0.9349198761484702, 1, "root-fraction-base-fifth"),
    RootCase("(1/10)⌄2", 0.31622776601683794, 1, "root-fraction-base-tenth"),
    RootCase("(2/3)^(1/2)", 0.816496580927726, 1, "pow-half-fraction-base"),
    RootCase("(9007199254740993)⌄2", 94906265.62425156, 1, "root-integer-base-past-2-53"),
    RootCase(
        "(-9007199254740993)⌄3", -208063.83068357586, 1, "root-negative-integer-base-past-2-53"
    ),
    RootCase("(9223372036854775807)⌄3", 2097152.0, 1, "root-int64-max-base"),
    RootCase("(999999999999999999/1000000000000000000)⌄2", 1.0, 1, "root-fraction-base-near-one"),
    RootCase(
        "(1/9223372036854775807)⌄7", 0.001953125, 1, "root-fraction-base-int64-max-denominator"
    ),
    RootCase("(355/113)⌄1000", 1.0011453854241978, 1, "root-fraction-base-degree-1000"),
    RootCase("(-10)⌄5", -1.5848931924611134, 1, "root-fifth-minus-ten"),
    RootCase("2⌄3", 1.2599210498948732, 0, "root-cube-two"),
    RootCase("3⌄3", 1.4422495703074083, 0, "root-cube-three"),
    RootCase("10⌄3", 2.154434690031884, 0, "root-cube-ten"),
    RootCase("(0.5)⌄3", 0.7937005259840998, 0, "root-cube-half"),
    RootCase("2⌄2", 1.4142135623730951, 0, "root-square-two"),
    RootCase("(1.5)⌄2", 1.224744871391589, 0, "root-square-one-and-half"),
    RootCase("2⌄7", 1.1040895136738123, 0, "root-seventh-two"),
    RootCase("100⌄5", 2.51188643150958, 0, "root-fifth-hundred"),
    RootCase("5⌄10", 1.174618943088019, 0, "root-tenth-five"),
    RootCase("2⌄(-3)", 0.7937005259840998, 0, "root-minus-cube-two"),
    RootCase("(2.5)⌄4", 1.2574334296829355, 0, "root-fourth-two-and-half"),
    RootCase("17⌄6", 1.6035216215125492, 0, "root-sixth-seventeen"),
    RootCase("(-2)⌄3", -1.2599210498948732, 0, "root-cube-minus-two"),
    RootCase(
        "(7.476256816597498e-159)⌄(-4)", 3.4007832048414286e39, 0, "root-midpoint-minus-fourth"
    ),
    RootCase("(2.114202629437795e-81)⌄16", 9.074478228903526e-06, 0, "root-midpoint-sixteenth"),
    RootCase(
        "(2.884203279707124e-41)⌄(-20)", 106.41398492378998, 0, "root-midpoint-minus-twentieth"
    ),
    # #231: a power the exact kernel refused, from its exact base and exponent.
    RootCase(
        "(-2)^(1.0000000000001)",
        complex(-2.0000000000001386, -6.283185307180022e-13),
        1,
        "pow-negative-base-near-one",
    ),
    RootCase(
        "(-2)^(0.5000000000001)",
        complex(-4.4428829381586743e-13, 1.414213562373193),
        1,
        "pow-negative-base-near-half",
    ),
    RootCase(
        "(-2)^(1.1)", complex(-2.0386342710747227, -0.6623924280875912), 1, "pow-negative-base-1-1"
    ),
    RootCase(
        "(-2)^(2.9999999999999)",
        complex(-7.999999999999446, 2.5132741228716605e-12),
        1,
        "pow-negative-base-near-three",
    ),
    # Real first: an odd denominator's irrational root is not raised as a double, its error
    # grows with the numerator.
    RootCase("(-2)^{70/3}", 10568983.798516532, 1, "pow-negative-base-odd-q-large-p"),
    RootCase("(-2)^{71/3}", -13316085.163748855, 1, "pow-negative-base-odd-q-odd-p"),
    RootCase("(-17)^{8711/675}", -7571312841329545.0, 1, "pow-negative-base-large-odd-q"),
    RootCase("(-10)^{22/7}", 1389.4954943731377, 1, "pow-negative-base-seventh"),
    RootCase("(-3)^{5/3}", -6.240251469155712, 1, "pow-negative-base-five-thirds"),
    RootCase("(-2)⌄(3/70)", 10568983.798516532, 1, "root-negative-base-fractional-degree"),
    RootCase("min(-2,-1)^{70/3}", 10568983.798516532, 1, "pow-negative-int64-base-odd-q"),
    RootCase(
        "intdiv(-34,2)^{8711/675}", -7571312841329545.0, 1, "pow-negative-int64-base-large-odd-q"
    ),
    RootCase(
        "\\root{-2}{3/70}", 10568983.798516532, 1, "latex-root-negative-base-fractional-degree"
    ),
    RootCase(
        "(-2)^{3001/3}", -1.3500162493375152e301, 1, "pow-negative-base-odd-q-near-double-max"
    ),
    RootCase(
        "(-2)^{-3001/3}", -7.407318248878291e-302, 1, "pow-negative-base-odd-q-near-double-min"
    ),
    RootCase("(-7/5)^{10/3}", 3.0696824570713526, 1, "pow-negative-fraction-odd-q"),
    RootCase("(-3)^{0.6}", -1.9331820449317627, 1, "pow-negative-base-typed-decimal"),
    RootCase("(-2)^(3/2)", complex(0.0, -2.8284271247461903), 1, "pow-three-halves-axis"),
    RootCase("(-1/2)^(3/2)", complex(0.0, -0.3535533905932738), 1, "pow-half-three-halves-axis"),
    RootCase("(-2)^(7/4)", complex(2.378414230005442, -2.378414230005442), 1, "pow-seven-quarters"),
    RootCase("(-8)^(5/6)", complex(-4.898979485566356, 2.8284271247461903), 1, "pow-five-sixths"),
    RootCase(
        "(-10)^(301/2)", complex(0.0, 3.1622776601683793e150), 1, "pow-half-integer-large-axis"
    ),
    RootCase(
        "(-3)^(609803/1058)",
        complex(3.8745589136552445e274, 9.2182330420805e274),
        1,
        "pow-negative-base-large-angle",
    ),
    RootCase(
        "(-2)^(0.3333333333333)",
        complex(0.6299605249475363, 1.0911236359716303),
        1,
        "pow-negative-base-near-third",
    ),
    RootCase("(-2)^(0.5)", complex(0.0, 1.4142135623730951), 1, "pow-decimal-half"),
    RootCase("(-4)^(1/2)", complex(0.0, 2.0), 1, "pow-half-minus-four"),
    RootCase("(-1)^(1/2)", complex(0.0, 1.0), 1, "pow-half-minus-one"),
    RootCase(
        "(-3)^(1/4)", complex(0.9306048591020996, 0.9306048591020996), 1, "pow-quarter-minus-three"
    ),
    RootCase(
        "(-2)^(1/4)", complex(0.8408964152537145, 0.8408964152537145), 1, "pow-quarter-minus-two"
    ),
    RootCase(f"{I64_MIN}^(1/2)", complex(0.0, 3037000499.97605), 1, "pow-half-int64-min"),
    RootCase("17^(8711/674)", 7993386127887876.0, 1, "pow-positive-base-fraction"),
    RootCase("(17)⌄(674/8711)", 7993386127887876.0, 1, "root-fraction-degree-17"),
    RootCase("17^(-8711/674)", 1.251034272585846e-16, 1, "pow-negative-fraction"),
    RootCase("(1/2)^(8711/674)", 0.00012864363123970833, 1, "pow-half-base-fraction"),
    RootCase("(38/3)^(20993/82)", 1.9724528358173784e282, 1, "pow-non-dyadic-base"),
    RootCase("29^(9973/1000)", 384145042658027.44, 1, "pow-29-fraction"),
    RootCase("2^(1000001/1000)", 1.0722515778205376e301, 1, "pow-two-near-1000"),
    RootCase("7^(3001/10)", 4.110757031007188e253, 1, "pow-seven-tenths"),
    RootCase("10^(331897/1242)", 1.6898894438436359e267, 1, "pow-ten-large"),
    RootCase("11^(1005956/3671)", 2.3470978086479803e285, 1, "pow-eleven-large"),
    RootCase("10^(185396/641)", 1.6956225092842887e289, 1, "pow-ten-near-1e289"),
    RootCase("27^(720892/4087)", 2.9742381884890863e252, 1, "pow-27-large"),
    RootCase("20^(39129/1157)", 1.0000053740448948e44, 1, "pow-twenty-midpoint"),
    RootCase("10^(22/7)", 1389.4954943731377, 1, "pow-ten-twenty-two-sevenths"),
    RootCase("⏨(22/7)", 1389.4954943731377, 1, "pow10-twenty-two-sevenths"),
    RootCase("⏨(331897/1242)", 1.6898894438436359e267, 1, "pow10-large"),
    RootCase("3^(1/3)", 1.4422495703074083, 1, "pow-cube-root-three"),
    RootCase("2^(1/10)", 1.0717734625362931, 1, "pow-tenth-root-two"),
    RootCase("⏨(-1/2)", 0.31622776601683794, 1, "pow10-minus-half"),
    RootCase("(17)⌄(3)", 2.571281590658235, 1, "root-cube-17"),
    RootCase("(-2)^(1/9007199254740993)", -1.0, 1, "pow-parity-past-2-53"),
    RootCase("(-2)⌄(9007199254740993)", -1.0, 1, "root-parity-past-2-53"),
    RootCase("(-2)^(-1/9007199254740993)", -0.9999999999999999, 1, "pow-minus-parity-past-2-53"),
    RootCase("(-2)^(1/9007199254740991)", -1.0, 1, "pow-odd-below-2-53"),
    RootCase(f"{I64_MIN}⌄(9223372036854775807)", -1.0, 1, "root-int64-min-odd-degree"),
    RootCase(f"(2)⌄{I64_MIN}", 1.0, 1, "root-int64-min-degree"),
    RootCase(
        f"(-1)⌄{I64_MIN}", complex(1.0, -3.4061215800865545e-19), 1, "root-int64-min-degree-complex"
    ),
    RootCase(
        "\\sum_{n=1}^{10} (-2)^{1+n/10000000000000}",
        complex(-20.000000000007624, -3.455751918950449e-11),
        1,
        "sum-negative-base-near-one",
        rel=1e-14,
    ),
    RootCase("ln(999999999999999999/1000000000000000000)", -1e-18, 0, "ln-just-below-one"),
    RootCase("ln(1000000000000000001/1000000000000000000)", 1e-18, 0, "ln-just-above-one"),
    RootCase(
        "ln(9007199254740993/9007199254740992)", 1.1102230246251565e-16, 0, "ln-past-2-53-near-one"
    ),
    RootCase(
        "ln(9223372036854775807/9223372036854775806)",
        1.0842021724855044e-19,
        0,
        "ln-int64-edge-near-one",
    ),
    RootCase(
        "ln(-1000000000000000001/1000000000000000000)",
        complex(1e-18, 3.141592653589793),
        0,
        "ln-just-below-minus-one",
    ),
    RootCase("ln(7/3)", 0.8472978603872036, 0, "ln-fraction-outside-the-band"),
    RootCase(
        "ln(4503599627370495/4503599627370496)",
        -2.2204460492503136e-16,
        0,
        "ln-fraction-the-cast-holds",
    ),
    RootCase(f"ln({I64_MIN})", complex(43.66827237527655, 3.141592653589793), 0, "ln-int64-min"),
    RootCase(
        "log(1000000000000000001/1000000000000000000)",
        4.342944819032518e-19,
        0,
        "log-just-above-one",
    ),
    RootCase(
        "log(-1000000000000000001/1000000000000000000)",
        complex(4.342944819032518e-19, 1.3643763538418414),
        0,
        "log-just-below-minus-one",
    ),
    RootCase("log(-1)", complex(0.0, 1.3643763538418414), 0, "log-minus-one"),
    RootCase("log(-1000)", complex(3.0, 1.3643763538418414), 0, "log-minus-thousand"),
    RootCase("log(11)", 1.0413926851582251, 0, "log-eleven"),
    RootCase("log(11/19)", -0.23736091579460392, 0, "log-fraction-in-the-band"),
    # A power or a root of e runs as exp of its exponent (#241). e^{e} keeps its exponent's ulp.
    RootCase("e^{10}", 22026.465794806718, 0, "e-pow-ten"),
    RootCase("e^{70}", 2.515438670919167e30, 0, "e-pow-seventy"),
    RootCase("e^{100}", 2.6881171418161356e43, 0, "e-pow-hundred"),
    RootCase("e^{700}", 1.0142320547350045e304, 0, "e-pow-seven-hundred"),
    RootCase("e^{709}", 8.218407461554972e307, 0, "e-pow-709"),
    RootCase("e^{-70}", 3.975449735908647e-31, 0, "e-pow-minus-seventy"),
    RootCase("e^{e}", 15.154262241479264, 1, "e-pow-e"),
    RootCase("e²", 7.38905609893065, 0, "e-sqr"),
    RootCase("(e)²", 7.38905609893065, 0, "e-paren-sqr"),
    RootCase("e³", 20.085536923187668, 0, "e-cube"),
    RootCase("((e))³", 20.085536923187668, 0, "e-two-parens-cube"),
    RootCase("³√e", 1.3956124250860895, 0, "e-cbrt-sign"),
    RootCase("cbrt(e)", 1.3956124250860895, 0, "e-cbrt-call"),
    RootCase("cbrt((e))", 1.3956124250860895, 0, "e-cbrt-call-paren"),
    RootCase("e^{709.5}", 1.3549863193146328e308, 0, "e-pow-past-the-range-rule"),
    RootCase("e^{-708}", 3.307553003638408e-308, 0, "e-pow-minus-708"),
    # #240: an integer past 2^53 next to a double the user wrote stays that double.
    RootCase(
        "9007199254740993*1e-1", 900719925474099.2, 0, "int-past-2-53-times-double-stays-double"
    ),
    RootCase(
        "9007199254740993+1e-1", 9007199254740992.0, 0, "int-past-2-53-plus-double-stays-double"
    ),
    # A closed trig sum whose middle angle, 1952.5, is near a zero of the cosine.
    RootCase(
        "\\sum_{n=1}^{10} cos(355*n)", -2.4988755886512026e-08, 1, "closed-trig-near-a-cosine-zero"
    ),
    RootCase("-e^{2}", -7.38905609893065, 0, "e-pow-negated"),
    RootCase("e⁻¹", 0.36787944117144233, 0, "e-recip"),
    RootCase("√e", 1.6487212707001282, 0, "e-sqrt-sign"),
    RootCase("√(e)", 1.6487212707001282, 0, "e-sqrt-paren"),
    RootCase("√((e))", 1.6487212707001282, 0, "e-sqrt-two-parens"),
    RootCase("e^{1/2}", 1.6487212707001282, 0, "e-pow-half"),
    RootCase("e^{1/3}", 1.3956124250860895, 0, "e-pow-third"),
    RootCase("e^{0.1}", 1.1051709180756477, 0, "e-pow-tenth"),
    RootCase("e^{i}", complex(0.5403023058681398, 0.8414709848078965), 0, "e-pow-i"),
    RootCase("e^{0}", 1.0, 0, "e-pow-zero"),
    RootCase("e^{1}", 2.718281828459045, 0, "e-pow-one"),
    RootCase("e^{}", 1.0, 0, "e-pow-empty"),
    RootCase(
        "e^{709+i}", complex(4.4404245020420765e307, 6.915551420227227e307), 1, "e-pow-709-plus-i"
    ),
    RootCase("(-e)^{2}", 7.3890560989306495, 0, "minus-e-is-no-e"),
    RootCase("(e)⌄(1/70)", 2.515438670919167e30, 0, "e-flat-root-seventieth"),
    RootCase("e⌄e⌄2", 1.8340573791984875, 0, "e-flat-root-chained"),
    RootCase("(e)⌄(3)", 1.3956124250860895, 0, "e-flat-root-three"),
    RootCase("(e)⌄(-2)", 0.6065306597126334, 0, "e-flat-root-minus-two"),
    RootCase("e⌄-2", 0.6065306597126334, 0, "e-flat-root-bare-minus-two"),
    RootCase("e⌄e", 1.444667861009766, 0, "e-flat-root-self-degree"),
    RootCase("(e)⌄(10^{6})", 1.0000010000005, 0, "e-flat-root-million"),
    RootCase("(e)⌄(i)", complex(0.5403023058681398, -0.8414709848078965), 0, "e-flat-root-i"),
    # A sum of powers of a rounded ratio, against python-flint on the ratio the double holds.
    RootCase("\\sum_{n=1}^{100} e^{n}", 4.252538703689276e43, 1, "closed-geometric-of-e"),
    RootCase(
        "\\sum_{n=1}^{100} e^{n/2}", 1.3176898420599868e22, 1, "closed-geometric-of-a-root-of-e"
    ),
    RootCase(
        "\\sum_{n=1}^{100} (e^{2})^{n}", 8.356966148883711e86, 1, "closed-geometric-of-a-power-of-e"
    ),
    RootCase("\\sum_{n=1}^{5} (e^{n})^{2}", 25472.839781473256, 1, "closed-geometric-of-e-squared"),
    RootCase(
        "\\sum_{n=1}^{300} sin((√2)*n)", 1.0895176948083445, 1, "closed-trig-irrational-slope"
    ),
    RootCase(
        "\\sum_{n=1}^{300} cos((√3)*n+1)",
        -0.6431463341493157,
        1,
        "closed-trig-irrational-slope-and-phase",
    ),
    RootCase("\\sum_{n=1}^{300} sin(e^{3}*n)", 0.04575166039618791, 1, "closed-trig-slope-of-e"),
    RootCase(
        "\\sum_{n=1}^{300} e*sin((√2)*n+π/5)",
        0.6682492496846637,
        1,
        "closed-trig-symbol-coefficient",
    ),
    RootCase("\\sum_{n=1}^{300} cos(n/7+1/2)", -7.473211685257669, 1, "closed-trig-fraction-slope"),
    RootCase(
        "\\sum_{n=1}^{300} sin((2*π+1e-10)*n)",
        4.515e-06,
        1,
        "closed-trig-slope-just-past-a-full-turn",
    ),
    RootCase(
        "\\sum_{n=1}^{10^{12}} sin((√2)*n)",
        1.1752466578626346,
        1,
        "closed-trig-irrational-slope-to-1e12",
    ),
    RootCase(
        "\\sum_{n=10^{16}}^{10^{16}+2} sin((√2)*n)",
        0.7779799128551437,
        1,
        "closed-trig-irrational-slope-past-2-53",
    ),
    RootCase(
        "\\sum_{n=-10^{16}}^{1} sin((√2)*n)",
        0.2280089531012242,
        1,
        "closed-trig-irrational-slope-from-below-minus-2-53",
    ),
    RootCase(
        "\\sum_{n=1}^{3} sin(n+(√2)*10^{16})",
        0.10195484247624706,
        1,
        "closed-trig-irrational-phase-past-2-53",
    ),
    RootCase(
        "\\sum_{n=1}^{10} ((√2)*n+1)^{3}",
        11109.337290148786,
        1,
        "closed-poly-irrational-coefficients",
    ),
    RootCase(
        "\\sum_{n=1}^{300} (√2)^{n}", 4.8729284293023956e45, 1, "closed-geometric-irrational-ratio"
    ),
    RootCase(
        "\\sum_{n=1}^{300} e^{(√2)*n}",
        2.379660534887207e184,
        1,
        "closed-geometric-irrational-exponent",
    ),
    RootCase(
        "\\sum_{n=1}^{3} sin(10^{6}*sin(π/7)*n)",
        0.09219039674161535,
        1,
        "closed-trig-slope-of-a-sine",
    ),
    RootCase(
        "\\sum_{n=1}^{3} sin((\\sum_{m=1}^{10000} (√2)*m)*n)",
        0.13968847529698375,
        1,
        "closed-trig-slope-of-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{3} sin((\\sum_{m=1}^{3} floor(m/2))*n+√(2+1)*10^{6})",
        0.08476163609398511,
        1,
        "closed-trig-phase-beside-a-loop",
    ),
    RootCase(
        "\\sum_{n=1}^{3} n*(\\sum_{m=1}^{10^{16}} sin((√2)*m))",
        4.5585419573490675,
        1,
        "closed-poly-of-a-closed-sum-past-2-53",
    ),
    RootCase(
        "\\sum_{n=1}^{3} (\\sum_{m=1}^{10^{16}} sin((√2)*m))*2^{n}",
        10.636597900481158,
        1,
        "closed-geometric-of-a-closed-sum-past-2-53",
    ),
    RootCase(
        "\\sum_{n=1}^{3} n*(3+\\sum_{m=1}^{10^{16}} cos((√3)*m))",
        17.597184923003027,
        1,
        "closed-poly-of-a-sum-and-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{2} ((\\sum_{m=1}^{10^{12}} sin((√2)*m))+max(n,2))",
        6.350493315725269,
        1,
        "loop-over-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{2} (max(n,2)+\\sum_{m=10^{16}}^{10^{16}+2} sin((√2)*m))",
        5.555959825710287,
        1,
        "loop-over-a-closed-sum-past-2-53",
    ),
    RootCase(
        "\\sum_{n=1}^{3} (tan(n)+\\sum_{m=1}^{10^{8}} sin((√2)*m))",
        -1.311421442441518,
        1,
        "loop-over-a-tangent-and-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{3} tan(n)*(\\sum_{m=1}^{10^{8}} sin((√2)*m))",
        0.13895121198398158,
        1,
        "loop-over-a-tangent-times-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{3} tan(n)*ln(2+\\sum_{m=1}^{10^{8}} sin((√2)*m))",
        -0.46103578519450666,
        2,
        "loop-over-a-tangent-times-a-log-of-a-closed-sum",
    ),
    RootCase(
        "\\prod_{n=1}^{2} (\\sum_{m=1}^{10^{8}} sin((√2)*m))",
        0.03254930289730905,
        1,
        "product-over-a-closed-sum",
    ),
    RootCase(
        "\\sum_{n=1}^{2} sum[ln(5),5]*gcd(n)",
        19.828313737302302,
        1,
        "loop-over-a-list-constant",
    ),
    RootCase(
        "\\sum_{n=1}^{3} (-1/2)!*n",
        10.634723105433096,
        1,
        "closed-poly-factorial-of-minus-half",
    ),
    RootCase(
        "\\sum_{n=1}^{2} (max(n,2)+\\sum_{m=1}^{7} sin(ln(e^{2*π})*m+1))",
        15.78059378731055,
        1,
        "closed-trig-whole-turn-slope-in-a-loop",
    ),
    RootCase("\\sum_{n=1}^{300} π^{n}", 2.0482115580591107e149, 1, "closed-geometric-ratio-of-pi"),
    RootCase("\\sum_{n=1}^{300} ((√2)^{2}/2)^{n}", 300.0, 1, "closed-geometric-ratio-that-is-one"),
    RootCase(
        "\\sum_{n=1}^{1000} (1+1e-10)^{n}",
        1000.0000500500016,
        1,
        "closed-geometric-ratio-near-one",
    ),
    RootCase(
        "\\sum_{n=1}^{3} sin(n+353)", -6.271848061755967e-05, 2, "closed-trig-middle-near-a-zero"
    ),
    RootCase(
        "\\sum_{n=1}^{1000} e^{n/10^{10}}",
        1000.0000500500016,
        1,
        "closed-geometric-exponent-near-zero",
    ),
]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in ROOT_CASES])
def test_root_correctly_rounded(case: RootCase) -> None:
    out = _eval(case.expr)
    assert type(out) is type(case.expected)
    assert isinstance(out, float | complex)
    for got, want in ((out.real, case.expected.real), (out.imag, case.expected.imag)):
        if want == 0:
            assert got == 0 and math.copysign(1.0, got) == 1.0, (got, want)
            continue
        # the ulp on got's side of want: below a power of two it is half the one above
        ulp = abs(math.nextafter(want, got) - want) if got != want else 0.0
        assert abs(got - want) <= max(case.ulps * ulp, case.rel * abs(want)), (got, want)


# ============================================================================
# Rational arithmetic edge cases
# ============================================================================


class TestRational:
    """Rational arithmetic: exact results, downcast, promotion, errors, no-crash."""

    # -- Exact Rational results (num/den check) --
    @pytest.mark.parametrize(
        ("expr", "num", "den"),
        [
            # basic four ops
            param("1+2", 3, 1, id="add-integers"),
            param("7-3", 4, 1, id="sub-integers"),
            param("3*4", 12, 1, id="mul-integers"),
            param("10/3", 10, 3, id="div-integers-non-trivial"),
            param("1/3 + 2/3", 1, 1, id="frac-add-to-one"),
            param("1/2 + 1/3", 5, 6, id="frac-add-diff-denom"),
            param("3/4 - 1/4", 1, 2, id="frac-sub-same-denom"),
            param("2/3 * 3/4", 1, 2, id="frac-mul-cancels"),
            param("(2/3) / (4/5)", 5, 6, id="frac-div-frac"),
            # unary / negate
            param("-5", -5, 1, id="negate-int"),
            param("-(1/3)", -1, 3, id="negate-frac"),
            param("--5", 5, 1, id="double-negate"),
            # percent
            param("50%", 1, 2, id="percent-half"),
            param("200*50%", 100, 1, id="percent-mul"),
            param("1%", 1, 100, id="percent-one"),
            param("1/3 + 0.5", 5, 6, id="frac-plus-decimal-half"),
            param("0.25 + 0.75", 1, 1, id="decimal-quarter-sum"),
            param("0.1 + 0.2", 3, 10, id="decimal-point-one-plus-point-two"),
            param("6/4", 3, 2, id="auto-normalization"),
            param("(-6)/4", -3, 2, id="negative-result-normalization"),
            # identities
            param("(7/11) * 1", 7, 11, id="mul-identity"),
            param("(7/11) + 0", 7, 11, id="add-identity"),
            param("(3/7) - (3/7)", 0, 1, id="subtract-self-zero"),
            param("(3/7) * (7/3)", 1, 1, id="mul-reciprocal-one"),
            param("(-3) * (-4)", 12, 1, id="neg-times-neg"),
            param("0 + 0", 0, 1, id="zero-rational"),
            param("1/2/3/4/5/6/7", 1, 5040, id="chained-division"),
            # pow
            param("2^3", 8, 1, id="pow-int-cubed"),
            param("3^4", 81, 1, id="pow-int-fourth"),
            param("(1/2)^3", 1, 8, id="pow-frac-cubed"),
            param("(2/3)^2", 4, 9, id="pow-frac-squared"),
            param("(3/5)^3", 27, 125, id="pow-frac-cubed-general"),
            param("5^0", 1, 1, id="pow-any-to-zero"),
            param("(7/11)^0", 1, 1, id="pow-frac-to-zero"),
            param("(7/11)^1", 7, 11, id="pow-frac-to-one"),
            param("(-2)^2", 4, 1, id="pow-neg-base-even"),
            param("(-2)^3", -8, 1, id="pow-neg-base-odd"),
            param("(-1/2)^4", 1, 16, id="pow-neg-frac-even"),
            param("(-1/2)^3", -1, 8, id="pow-neg-frac-odd"),
            param("1^100", 1, 1, id="pow-one-to-large"),
            param("(-1)^99", -1, 1, id="pow-neg-one-odd"),
            param("(-1)^100", 1, 1, id="pow-neg-one-even"),
            param("2^(-1)", 1, 2, id="pow-int-neg-one"),
            param("2^(-3)", 1, 8, id="pow-int-neg-three"),
            param("(2/3)^(-1)", 3, 2, id="pow-frac-reciprocal"),
            param("(2/3)^(-2)", 9, 4, id="pow-frac-neg-two"),
            param("(3/4)^(-3)", 64, 27, id="pow-frac-neg-three"),
            param("(-2)^(-1)", -1, 2, id="pow-neg-base-neg-exp"),
            param("(-2)^(-2)", 1, 4, id="pow-neg-base-neg-even"),
            param("2^61", 2**61, 1, id="pow-i64-boundary-fits"),
            param("3^{39}", 4052555153018976267, 1, id="pow-i64-largest-power-of-three"),
            param("(1/2)^(-61)", 2**61, 1, id="pow-neg-exp-i64-boundary-fits"),
            param("(1/4)^(1/2)", 1, 2, id="pow-frac-exp-exact-half"),
            param("8^(1/3)", 2, 1, id="pow-frac-exp-cbrt8"),
            param("27^(2/3)", 9, 1, id="pow-frac-exp-27-2-3"),
            param("4^(1/2)", 2, 1, id="pow-frac-exp-sqrt4"),
            param("9^(1/2)", 3, 1, id="pow-frac-exp-sqrt9"),
            param("16^(1/4)", 2, 1, id="pow-frac-exp-fourth-root"),
            param("4^(3/2)", 8, 1, id="pow-frac-exp-4-3-2"),
            param("(-8)^(1/3)", -2, 1, id="pow-neg-base-cube-root"),
            param("(-8)^2", 64, 1, id="pow-neg-base-square"),
            param("2^{2^{2^{2}}}", 65536, 1, id="pow-chain-2-2-2-2"),
            param("(2^3) + (3^2)", 17, 1, id="pow-then-add"),
            param("(1/2)^2 * 8", 2, 1, id="pow-then-mul"),
            # log base equal to its value cancels exactly
            param("log(10)", 1, 1, id="log-base-ten-of-ten-exact"),
            param(
                "(-9223372036854775807)⁻¹",
                -1,
                9223372036854775807,
                id="recip-of-minus-i64-max-stays-exact",
            ),
            param("(-8)⌄(1/3)", -512, 1, id="root-reciprocal-degree-stays-exact"),
            param(
                "(-9223372036854775807-1)⌄(-3)",
                -1,
                2097152,
                id="root-degree-minus-three-recip-i64-min",
            ),
            # ----------------------------
            # Variable assignment returns value (single-expression)
            # ----------------------------
            param("A = 1/2", 1, 2, id="assign-fraction-returns-value"),
            param("A = 2/3 * 3/4", 1, 2, id="assign-expr-result-rational"),
        ],
    )
    def test_stays_rational(self, expr: str, num: int, den: int) -> None:
        out = _eval(expr)
        assert isinstance(out, calc_native.Rational), (
            f"Expected Rational, got {type(out).__name__}: {out}"
        )
        assert out.numerator == num, f"numerator: expected {num}, got {out.numerator}"
        assert out.denominator == den, f"denominator: expected {den}, got {out.denominator}"

    # -- Downcast to float --
    @pytest.mark.parametrize(
        ("expr", "expected_approx"),
        [
            # irrational functions
            param("sqrt(2)", 1.4142135623730951, id="sqrt-irrational"),
            param("sqrt(3)", 1.7320508075688772, id="sqrt-three"),
            param("ln(2)", 0.6931471805599453, id="ln-drops-rational"),
            param("sin(1)", None, id="sin-drops-rational"),
            param("cos(1)", None, id="cos-drops-rational"),
            param("tan(1)", None, id="tan-drops-rational"),
            param("exp(1)", 2.718281828459045, id="exp-drops-rational"),
            param("exp(0)", 1.0, id="exp-zero"),
            # Used to pass by accident: libm's exp(log 2) happens to land on exactly 2.0,
            # exp(log 5) does not. The cancellation is structural now, not luck.
            param("exp(ln(2))", 2.0, id="exp-of-ln-two-exact"),
            # fractional exponent => irrational result
            param("2^(1/2)", 1.4142135623730951, id="pow-frac-exp-sqrt2"),
            param("3^(1/3)", 1.4422495703074083, id="pow-frac-exp-cbrt3"),
            # factorial of a fraction
            param("(1/2)!", 0.886226925452758, id="factorial-of-half"),
            param("(-1/2)!", 1.772453850905516, id="factorial-of-minus-half"),
            param("Γ(5/2)", 1.329340388179137, id="gamma-of-five-halves"),
        ],
    )
    def test_downcasts_to_float(self, expr: str, expected_approx: float | None) -> None:
        out = _eval(expr)
        assert isinstance(out, (int, float)), f"Expected float, got {type(out).__name__}: {out}"
        if expected_approx is not None:
            assert float(out) == pytest.approx(expected_approx)

    # -- Promote to complex --
    @pytest.mark.parametrize(
        ("expr", "exp_real", "exp_imag"),
        [
            param("sqrt(-1)", 0.0, 1.0, id="sqrt-neg-to-complex"),
            param("sqrt(-4)", 0.0, 2.0, id="sqrt-neg4-to-complex"),
            param("ln(-1)", 0.0, math.pi, id="ln-neg-to-complex"),
            param("log(-1)", 0.0, 1.364376353841841, id="log-neg-to-complex"),
        ],
    )
    def test_promotes_to_complex(self, expr: str, exp_real: float, exp_imag: float) -> None:
        out = _eval(expr)
        assert isinstance(out, complex), f"Expected complex, got {type(out).__name__}: {out}"
        assert out.real == pytest.approx(exp_real)
        assert out.imag == pytest.approx(exp_imag)

    # -- Promote to BigReal --
    @pytest.mark.parametrize(
        "expr",
        [
            param("1/3 + 10^309", id="rational-plus-bigreal"),
            param("(1/2)^(-62)", id="pow-neg-exp-i64-boundary-overflows"),
            param("(3/2)^100", id="pow-frac-overflow"),
            param("0.0000000001 * 0.0000000001", id="rational-denominator-overflows-i64"),
        ],
    )
    def test_promotes_to_bigreal(self, expr: str) -> None:
        out = _eval(expr)
        assert isinstance(out, calc_native.BigReal), (
            f"Expected BigReal, got {type(out).__name__}: {out}"
        )

    # -- Math errors --
    @pytest.mark.parametrize(
        "expr",
        [
            param("1/0", id="div-by-zero"),
            param("0/0", id="zero-div-zero"),
            param("(1/3)/0", id="frac-div-by-zero"),
            param("0^(-1)", id="zero-to-neg-power"),
            param("0^(-2)", id="zero-to-neg-even-power"),
            param("0^(-3)", id="zero-frac-neg-odd"),
            param("(0/1)^(-2)", id="zero-frac-neg-exp"),
            param("intdiv(7,0)", id="intdiv-by-zero"),
            param("(-1)!", id="factorial-of-negative-integer"),
            param("\\sum_{n=1}^{3} (n+(-1)!)", id="closed-sum-factorial-of-negative-integer"),
            param("Γ(0)", id="gamma-pole"),
            param("(5)⌄(0)", id="root-zero-degree"),
            param("0^(-1/2)", id="zero-to-neg-fraction"),
            param("0⌄(-2)", id="zero-root-neg-degree"),
            param("mod(2^{300},0)", id="mod-power-by-zero"),
            param("2^{64}/0", id="bigint-by-zero"),
        ],
    )
    def test_raises_math_error(self, expr: str) -> None:
        from tcalc.errors import Error

        with pytest.raises(Error, match="Math Error"):
            _eval(expr)

    # A power whose operands lose digits as doubles is more than 1 ulp off in double (#277).
    @pytest.mark.parametrize(
        "expr",
        [
            param(
                "(999999999999999999/1000000000000000000)^(1000000000000000001/2)",
                id="pow-base-near-one-past-2-53",
            ),
            param(
                "(9223372036854775807/9223372036854775806)^(9223372036854775805/2)",
                id="pow-base-near-one-int64-max",
            ),
            param(
                "(9007199255125041)^(900719925570883/455875633794574)",
                id="pow-base-past-2-53-two-ulps",
            ),
            param("mod(1e10000,7)", id="mod-literal-past-bit-bound"),
            param("mod(1e5000,7)", id="mod-literal-just-past-bit-bound"),
            param("mod(2^{300},1e5000)", id="mod-power-by-literal-past-bit-bound"),
            param("mod(1" + "0" * 80 + ".5,7)", id="mod-fractional-literal-past-the-line"),
            param("mod(2^{300},1" + "0" * 80 + ".5)", id="mod-power-by-fractional-literal"),
            param("mod(1,3e-400)", id="mod-quotient-past-bigreal-digits"),
            param("sin(10^{1000000})", id="sin-power-past-bit-bound"),
            param("\\sum_{n=1}^{10^{40}} sin(ln(3)*n)", id="closed-trig-slope-past-bigreal-digits"),
            param(
                "\\sum_{n=10^{40}}^{10^{40}+2} sin(ln(3)*n)",
                id="closed-trig-limits-past-bigreal-digits",
            ),
            param(
                "\\sum_{n=-10^{40}}^{1} sin(ln(3)*n)",
                id="closed-trig-lower-limit-past-bigreal-digits",
            ),
            param(
                "\\sum_{n=1}^{3} sin(n+ln(3)*10^{40})", id="closed-trig-phase-past-bigreal-digits"
            ),
            param(
                "\\sum_{n=1}^{2} (max(n,2)+\\sum_{m=10^{16}}^{10^{16}+n} sin((√2)*m))",
                id="closed-trig-limits-past-2-53-in-a-loop",
            ),
            param("\\sum_{n=1}^{10^{100}/3} 1", id="sum-limit-past-bigreal-digits"),
            param("\\sum_{n=1}^{10^{70}/3} 1", id="sum-limit-under-bigreal-noise"),
            param("\\sum_{n=1}^{π*10^{61}} 1", id="sum-limit-near-a-whole-under-the-noise"),
            param("\\sum_{n=1}^{10^{4933}} n", id="sum-limit-past-the-integers-bound"),
            param("\\prod_{n=1}^{10^{4933}} 2", id="prod-limit-past-the-integers-bound"),
            param("mod(1e100,3e-308)", id="mod-wide-quotient-past-the-line"),
            param("mod(2^{150}*2^{150},100e-1)", id="mod-power-product-by-a-double-ten"),
        ],
    )
    def test_raises_needs_multiprecision(self, expr: str) -> None:
        from tcalc.errors import Error

        with pytest.raises(Error, match="Math Error: needs multiprecision mode"):
            _eval(expr)

    # -- No-crash stress --
    @pytest.mark.parametrize(
        "expr",
        [
            param("2^63", id="pow-i64-overflow"),
            param("2^100", id="pow-huge-overflow"),
            param("(2^31) * (2^31)", id="large-numerator-mul"),
            param("1/(1+1/(1+1/(1+1/(1+1/2))))", id="deeply-nested-fraction"),
            param("2^20^20^20", id="pow-chain-huge"),
            param("2^(-200)", id="pow-large-neg-exp"),
            param("(1/2)^200", id="pow-frac-base-large-exp"),
        ],
    )
    def test_no_crash(self, expr: str) -> None:
        from tcalc.errors import Error

        try:
            out = _eval(expr)
        except Error:
            return
        assert isinstance(
            out,
            (int, float, complex, calc_native.BigInt, calc_native.BigReal, calc_native.Rational),
        )


# ============================================================================
# Stateful multi-line variable tests (shared env across lines)
# ============================================================================


def _to_int(v) -> int:
    if isinstance(v, calc_native.Rational):
        assert v.denominator == 1, f"expected integer Rational, got {v}"
        return v.numerator
    return int(v)


def _ev_multi(lines, *, assert_env_key=None, unit=None):
    from tcalc.core.native_eval import evaluate_branch
    from tcalc.core.parser import tokenize

    unit = calc_native.AngleUnit.RAD if unit is None else unit
    calc_native.clear_vars()
    calc = calc_native.Calculator()
    result = None
    for line in lines:
        result = evaluate_branch(tokenize(_canonicalize(line)), calc, unit)
    if assert_env_key is not None:
        # The store is native, so the binding is read back by evaluating the name.
        return evaluate_branch(tokenize(assert_env_key), calc, unit)
    return result


@pytest.mark.parametrize(
    ("lines", "assert_env_key", "check"),
    [
        param(
            ["A = [1, 2, 4, 5]", "mean(A)"],
            None,
            lambda v: v == 3.0,
            id="cross-line-collection-mean",
        ),
        param(
            ["a = 2", "b = 3", "ab"],
            None,
            lambda v: _to_int(v) == 6,
            id="implicit-mul-ab",
        ),
        param(
            ["a = 2", "b = 3", "ba"],
            None,
            lambda v: _to_int(v) == 6,
            id="implicit-mul-ba",
        ),
        param(
            ["A = 34", "A = A^2"],
            "A",
            lambda v: _to_int(v) == 1156,
            id="eager-self-reference",
        ),
        param(
            ["A = 2^4", "mean(A)"],
            None,
            lambda v: v == 16,
            id="scalar-var-feeds-mean",
        ),
        param(
            ["A = 1/2"],
            "A",
            lambda v: isinstance(v, calc_native.Rational),
            id="type-preserved-rational",
        ),
        param(
            ["a = √(2)", "\\sum_{n=1}^{40} sin(a*n)"],
            None,
            lambda v: v == pytest.approx(0.010052271826532996),
            id="variable-as-the-slope-of-a-sine",
        ),
    ],
)
def test_stateful_variable_cases(lines, assert_env_key, check) -> None:
    result = _ev_multi(lines, assert_env_key=assert_env_key)
    assert check(result)


# ============================================================================
# Superscript ^{} power + subscript _{} variable (script fold)
# ============================================================================


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("2^{3}", 8, id="caret-pow-simple"),
        param("(2+5)^{4}", 2401, id="caret-pow-paren-base"),  # (2+5)=7, 7^4
        param("2^{1+1}", 4, id="caret-pow-braced-exp"),
        param("2^{3^{2}}", 512, id="caret-pow-nested"),
    ],
)
def test_caret_power(expr, expected) -> None:
    assert _to_int(_eval(expr)) == expected


@pytest.mark.parametrize(
    ("lines", "check"),
    [
        param(["n_{2} = 5", "n_{2}"], lambda v: _to_int(v) == 5, id="subscript-bind-resolve"),
        param(
            ["n_{1} = 1", "n_{2} = 2", "n_{1} + n_{2}"],
            lambda v: _to_int(v) == 3,
            id="subscript-independent-names",
        ),
        param(
            ["n = 7", "n_{2} = 5", "n + n_{2}"],
            lambda v: _to_int(v) == 12,
            id="subscript-distinct-from-bare",
        ),
    ],
)
def test_subscript_variable(lines, check) -> None:
    assert check(_ev_multi(lines))


@pytest.mark.parametrize("expr", ["y_{7}", "2_{3}"])
def test_subscript_invalid_raises(expr) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error):
        _eval(expr)


# ============================================================================
# Constant table non-eval checks
# ============================================================================


def test_const_table_binding_shape() -> None:
    rows = {s.id: s for s in calc_native.const_table()}
    pi = rows[calc_native.ConstId.Pi]
    assert pi.symbol == "π"
    assert "pi" in pi.aliases
    assert isinstance(pi.value, float) and pi.value == math.pi
    iv = rows[calc_native.ConstId.Imaginary].value
    assert isinstance(iv, complex) and iv == 1j


def test_assign_to_constant_rejected() -> None:
    from tcalc.errors import CalculatorError

    with pytest.raises(CalculatorError) as e:
        _eval("pi = 3")
    assert "constant" in str(e.value)

    with pytest.raises(CalculatorError) as e:
        _eval("b_{W} = 5")
    assert "constant" in str(e.value)


@pytest.mark.parametrize(
    ("const_id", "symbol", "category", "value"),
    [
        param(
            calc_native.ConstId.PlanckHbar,
            "ℏ",
            calc_native.CategoryId.Universal,
            6.62607015e-34 / (2 * math.pi),
            id="hbar",
        ),
        param(
            calc_native.ConstId.Gravitation,
            "G",
            calc_native.CategoryId.Universal,
            6.67430e-11,
            id="G",
        ),
        param(
            calc_native.ConstId.VacuumImpedance,
            "Z₀",
            calc_native.CategoryId.Electromagnetism,
            376.730313412,
            id="Z0",
        ),
        param(
            calc_native.ConstId.ElementaryCharge,
            "ᵉ",
            calc_native.CategoryId.Electromagnetism,
            1.602176634e-19,
            id="elem-charge",
        ),
        param(
            calc_native.ConstId.Rydberg,
            "R_{∞}",
            calc_native.CategoryId.AtomicNuclear,
            10973731.568157,
            id="rydberg",
        ),
        param(
            calc_native.ConstId.ElectronMass,
            "mₑ",
            calc_native.CategoryId.AtomicNuclear,
            9.1093837139e-31,
            id="m_e",
        ),
        param(
            calc_native.ConstId.Avogadro,
            "Nₐ",
            calc_native.CategoryId.Chemistry,
            6.02214076e23,
            id="avogadro",
        ),
        param(
            calc_native.ConstId.AtomicMass,
            "mᵤ",
            calc_native.CategoryId.Chemistry,
            1.66053906892e-27,
            id="atomic-mass",
        ),
    ],
)
def test_physics_constant_spec(const_id, symbol, category, value) -> None:
    spec = {s.id: s for s in calc_native.const_table()}[const_id]
    assert spec.symbol == symbol
    assert spec.category == category
    assert isinstance(spec.value, float)
    assert spec.value == value  # exact: no float() cast, no tolerance


def test_every_constant_symbol_and_alias_tokenizes() -> None:
    for spec in calc_native.const_table():
        spellings = [spec.symbol, *spec.aliases]
        for s in spellings:
            branch = calc_native.tokenize_string(s)
            assert len(branch.tokens) == 1, f"{s!r} -> {len(branch.tokens)} tokens"
            tok = branch.tokens[0]
            if "_{" in s:
                assert tok.kind == calc_native.TokenKind.Latex, f"{s!r} -> {tok.kind}"
                assert tok.as_latex().kind == calc_native.LatexKind.Subscript
                continue
            assert tok.kind == calc_native.TokenKind.Const, f"{s!r} -> {tok.kind}"
            assert tok.as_const().id == spec.id, f"{s!r} -> {tok.as_const().id}, want {spec.id}"


# Iterated ops through _eval, so the editor round-trip and the binding layer are in the path.
# The closed-form matcher runs inside evaluate, so these pin its result type, not just its value.
@pytest.mark.parametrize(
    ("expr", "num", "den"),
    [
        param("\\sum_{n=1}^{4} n^{2}", 30, 1, id="sum-polynomial-faulhaber"),
        param("\\sum_{n=1}^{4} (n^{2}-3n)", 0, 1, id="sum-polynomial-multi-term"),
        param("\\sum_{n=1}^{4} 2^{n}", 30, 1, id="sum-geometric"),
        param("\\sum_{n=1}^{4} 2^{2n}", 340, 1, id="sum-geometric-affine-exponent"),
        param("\\sum_{n=1}^{5} (1/2)^{n}", 31, 32, id="sum-geometric-convergent-exact"),
        param("\\sum_{n=1}^{4} n^{2}/n", 10, 1, id="sum-exact-poly-division"),
        param("\\prod_{n=1}^{5} 2^{n}", 32768, 1, id="prod-geometric"),
        param("\\prod_{n=1}^{4} n", 24, 1, id="prod-factorial-brute"),
        param("\\sum_{n=1}^{4} 1/n", 25, 12, id="sum-harmonic-brute"),
        # The symbolic-constant headline: every pi cancels, so this is 2n^2 - n and must come
        # back exact rather than as a double.
        param(
            "\\sum_{n=1}^{4} ((π-n)^{2} - π^{2} + n^{2} + 2π n - n)",
            50,
            1,
            id="sum-constants-cancel-exactly",
        ),
    ],
)
def test_iterated_stays_rational(expr: str, num: int, den: int) -> None:
    out = _eval(expr)
    assert isinstance(out, calc_native.Rational), (
        f"Expected Rational, got {type(out).__name__}: {out}"
    )
    assert out.numerator == num, f"numerator: expected {num}, got {out.numerator}"
    assert out.denominator == den, f"denominator: expected {den}, got {out.denominator}"


@pytest.mark.parametrize(
    ("expr", "expected"),
    [
        param("\\sum_{n=1}^{4} π n", 10.0 * math.pi, id="sum-scaled-polynomial"),
        param("\\sum_{n=1}^{5} π 2^{n}", 62.0 * math.pi, id="sum-scaled-geometric"),
        param("\\sum_{n=1}^{4} n/π", 10.0 / math.pi, id="sum-polynomial-over-constant"),
        param("\\sum_{n=1}^{4} e n", 10.0 * math.e, id="sum-scaled-by-euler"),
        param(
            "\\sum_{n=1}^{4} π^{n}",
            sum(math.pi**m for m in range(1, 5)),
            id="sum-irrational-ratio",
        ),
        param(
            "\\sum_{n=1}^{4} n^{π}",
            sum(float(m) ** math.pi for m in range(1, 5)),
            id="sum-constant-exponent-brute",
        ),
        param(
            "\\sum_{n=1}^{10} sin(n)",
            sum(math.sin(m) for m in range(1, 11)),
            id="sum-trig-dirichlet",
        ),
        param(
            "\\sum_{n=1}^{10} π sin(n)",
            math.pi * sum(math.sin(m) for m in range(1, 11)),
            id="sum-scaled-trig",
        ),
        param("\\prod_{n=1}^{4} π", math.pi**4, id="prod-constant-brute"),
        param(
            "\\sum_{n=1}^{10} sin(mod(n,5))", 2.2701718487710343, id="sum-trig-of-a-remainder-364"
        ),
        param(
            "\\sum_{n=1}^{10} cos(mod(n,5))",
            -1.03896129628612,
            id="sum-trig-of-a-cos-remainder-364",
        ),
        param(
            "\\sum_{n=1}^{10} sin(intdiv(n,3))",
            5.534545251020469,
            id="sum-trig-of-a-whole-quotient-364",
        ),
        param("\\sum_{n=1}^{10} sin(min(n,5))", -4.618459723593314, id="sum-trig-of-a-min-364"),
        param("\\sum_{n=1}^{10} sin(max(n,5))", -3.5595946518200607, id="sum-trig-of-a-max-364"),
        param(
            "\\sum_{n=1}^{10} sin(n^{3}-3*n^{2})", 2.09097633055083, id="sum-trig-of-a-cubic-364"
        ),
        param(
            "\\sum_{n=1}^{1000} sin(n^{2}/10^{10})",
            0.03338334997610706,
            id="sum-trig-of-a-small-square-364",
        ),
        param(
            "\\sum_{n=1}^{100} sin(√(n)/10^{10})",
            6.714629471031478e-08,
            id="sum-trig-of-a-small-root-364",
        ),
        param(
            "\\sum_{n=1}^{100} sin(1/(n+10^{4}))",
            0.009949835803665583,
            id="sum-trig-of-a-small-reciprocal-364",
        ),
        param("\\sum_{n=1}^{5} (e^{n}-e^{-n})", 232.62612860763446, id="sum-of-two-powers-of-e"),
        param("\\sum_{n=1}^{5} (2*e)^{n}", 5818.468575250899, id="sum-of-powers-of-twice-e"),
        param(
            "\\sum_{n=1}^{5} (e*φ)^{n}", 2128.975216004506, id="sum-of-powers-of-e-times-a-constant"
        ),
        param(
            "\\sum_{n=1}^{5} (e*√(2))^{n}", 1133.3770305572318, id="sum-of-powers-of-e-times-a-root"
        ),
        param(
            "\\sum_{n=1}^{4} (1e-9-1)^{n}",
            -1.999999943436137e-09,
            id="sum-of-an-even-count-near-minus-one",
        ),
        param(
            "\\sum_{n=1}^{5} (1e-9-1)^{n}",
            -0.9999999970000001,
            id="sum-of-an-odd-count-near-minus-one",
        ),
    ],
)
def test_iterated_real_values(expr: str, expected: float) -> None:
    out = _eval(expr)
    if isinstance(out, calc_native.Rational):
        out = out.to_double()
    assert isinstance(out, (int, float)), f"Expected a real, got {type(out).__name__}: {out}"
    assert float(out) == pytest.approx(expected)


@pytest.mark.parametrize(
    "expr",
    [
        param("\\sum_{n=1}^{3} n/0", id="sum-zero-divisor"),
        param("\\sum_{n=1}^{3} \\frac{n}{0}", id="sum-zero-divisor-frac"),
        param("\\sum_{n=1}^{3} ln(1)/(n-2)", id="sum-zero-double-over-a-zero-divisor"),
        param("\\prod_{n=1}^{3} ln(1)/(n-2)", id="prod-zero-double-over-a-zero-divisor"),
        param(
            "\\sum_{n=3}^{12} ln(1)/((1e-1*n-6e-1)*(1e-1*n-7e-1)*(1e-1*n-8e-1))",
            id="sum-zero-double-over-three-zeros-in-a-row",
        ),
        param(
            "\\sum_{n=10^{17}}^{10^{17}+2} ln(1)/(n-10^{17}-1)",
            id="sum-zero-double-over-a-zero-past-double",
        ),
        param(
            "\\sum_{n=1}^{10^{30}} ln(1)/(n-10^{25})", id="sum-zero-double-over-a-zero-past-int64"
        ),
        param(
            "\\sum_{n=1}^{3} ln(1)/((n-√(2))*(n-2))", id="sum-zero-double-over-a-rounded-divisor"
        ),
        param(
            "\\sum_{n=1}^{4} sin((n-√(3))*(n-3)/((n-√(3))*(n-3)))",
            id="sum-rounded-divisor-in-an-angle",
        ),
        param("\\sum_{n=1}^{9} ln(1)/(n-5)^{2}", id="sum-zero-divisor-that-keeps-its-sign"),
        param(
            "\\sum_{n=10^{17}+3}^{10^{17}+6} ln(1)/(1e-1*n-1e16)",
            id="sum-divisor-that-rounds-to-zero",
        ),
        param("\\sum_{n=-4}^{2} ln(1)/((n+2)*(n-5))", id="sum-zero-divisor-as-its-sign-falls"),
        param(
            "\\sum_{n=0}^{9} ln(1)/((1e-1*n-3e-1)*(n-4)*(n-5))",
            id="sum-zero-divisor-beside-a-rounded-zero",
        ),
    ],
)
def test_iterated_zero_divisor_raises(expr: str) -> None:
    from tcalc.errors import Error

    with pytest.raises(Error, match="Math Error"):
        _eval(expr)


def _eval_unit(expr: str, unit: calc_native.AngleUnit) -> object:
    from tcalc.core.native_eval import evaluate_branch
    from tcalc.core.parser import tokenize

    calc_native.clear_vars()
    return evaluate_branch(tokenize(_canonicalize(expr)), calc_native.Calculator(), unit)


@pytest.mark.parametrize(
    ("expr", "unit", "num", "den"),
    [
        param(r"sin(\frac{π}{6})", calc_native.AngleUnit.RAD, 1, 2, id="sin-pi-over-6-latex"),
        param(r"cos(\frac{π}{3})", calc_native.AngleUnit.RAD, 1, 2, id="cos-pi-over-3-latex"),
        param(r"tan(\frac{π}{4})", calc_native.AngleUnit.RAD, 1, 1, id="tan-pi-over-4-latex"),
        param(r"sin(\frac{π}{2})", calc_native.AngleUnit.RAD, 1, 1, id="sin-pi-over-2-latex"),
        param(r"sin(\frac{3π}{2})", calc_native.AngleUnit.RAD, -1, 1, id="sin-3pi-over-2-latex"),
        param("sin(π)", calc_native.AngleUnit.RAD, 0, 1, id="sin-pi"),
        param("cos(π)", calc_native.AngleUnit.RAD, -1, 1, id="cos-pi"),
        param(
            "\\sum_{n=1}^{9223372036854775807} sin(π)",
            calc_native.AngleUnit.RAD,
            0,
            1,
            id="sum-of-sin-pi-361",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775807} cos(π/2)",
            calc_native.AngleUnit.RAD,
            0,
            1,
            id="sum-of-cos-half-pi-361",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775807} sin(180)",
            calc_native.AngleUnit.DEG,
            0,
            1,
            id="sum-of-sin-180-deg-361",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775807} sin(200)",
            calc_native.AngleUnit.GRAD,
            0,
            1,
            id="sum-of-sin-200-grad-361",
        ),
        param("sin(30)", calc_native.AngleUnit.DEG, 1, 2, id="sin-30-deg"),
        param("cos(60)", calc_native.AngleUnit.DEG, 1, 2, id="cos-60-deg"),
        param("cos(120)", calc_native.AngleUnit.DEG, -1, 2, id="cos-120-deg"),
        param("tan(45)", calc_native.AngleUnit.DEG, 1, 1, id="tan-45-deg"),
        param(
            r"2sin(\frac{π}{6})",
            calc_native.AngleUnit.RAD,
            1,
            1,
            id="exactness-survives-multiplication",
        ),
        # Behavior net for the exact-rule extraction. Each row reaches the exact path by a
        # different route: a rational-zero argument, the bare infix form, a double literal,
        # a compound argument.
        param("sin(2-2)", calc_native.AngleUnit.RAD, 0, 1, id="sin-rational-zero-arg"),
        param("sin π", calc_native.AngleUnit.RAD, 0, 1, id="sin-pi-infix"),
        param("sin(30.0)", calc_native.AngleUnit.DEG, 1, 2, id="sin-deg-double-literal"),
        param("sin(15+15)", calc_native.AngleUnit.DEG, 1, 2, id="sin-deg-compound-arg"),
        param("sin 30", calc_native.AngleUnit.DEG, 1, 2, id="sin-deg-infix"),
        param(
            "\\sum_{n=1}^{10} sin(90*mod(n,3))",
            calc_native.AngleUnit.DEG,
            4,
            1,
            id="sum-trig-of-a-remainder-deg-364",
        ),
    ],
)
def test_trig_exact_at_rational_turns(
    expr: str, unit: calc_native.AngleUnit, num: int, den: int
) -> None:
    """A trig value that is rational comes back exact, with the Rational type, not a double one
    ULP away. Full type and value, no float() and no tolerance."""
    out = _eval_unit(expr, unit)
    assert isinstance(out, calc_native.Rational)
    assert out.numerator == num
    assert out.denominator == den


@pytest.mark.parametrize(
    ("expr", "unit", "expected"),
    [
        param("sin(0)", calc_native.AngleUnit.RAD, 0.0, id="sin-lone-zero-declines"),
        param("sin((2))", calc_native.AngleUnit.RAD, 0.9092974268256817, id="sin-paren-declines"),
        param("sin(2+3)", calc_native.AngleUnit.RAD, -0.9589242746631385, id="sin-sum-declines"),
        param("sin(√(2)*π)", calc_native.AngleUnit.RAD, -0.9639025328498773, id="sin-root-of-2-pi"),
        param(
            "\\sum_{n=1}^{3} 2*sin(sqrt(2)*1e-10*n)",
            calc_native.AngleUnit.RAD,
            1.697056274847714e-09,
            id="closed-sum-small-double-slope",
        ),
        param(
            "\\sum_{n=1}^{3} cos(180*√(2)*√(2)*n)",
            calc_native.AngleUnit.DEG,
            3.0,
            id="closed-trig-double-slope-at-a-full-turn",
        ),
        param(
            "\\sum_{n=1}^{1000000} sin(π*n+1)",
            calc_native.AngleUnit.RAD,
            0.0,
            id="sum-of-sin-half-turns-phase-1-362",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775806} sin(π*n+1)",
            calc_native.AngleUnit.RAD,
            0.0,
            id="sum-of-sin-half-turns-phase-1-int64-362",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775806} sin(π*n+e)",
            calc_native.AngleUnit.RAD,
            0.0,
            id="sum-of-sin-half-turns-phase-e-362",
        ),
        param(
            "\\sum_{n=1}^{9223372036854775804} cos(π/2*n+1)",
            calc_native.AngleUnit.RAD,
            0.0,
            id="sum-of-cos-quarter-turns-phase-1-362",
        ),
    ],
)
def test_trig_declines_stay_float(expr: str, unit: calc_native.AngleUnit, expected: float) -> None:
    """An argument the exact path cannot resolve comes back as a plain double, not a Rational.
    Exact equality: these are the values the numeric kernel already produces."""
    out = _eval_unit(expr, unit)
    assert isinstance(out, float)
    assert out == expected


@dataclass(frozen=True)
class TrigBigCase:
    expr: str
    unit: calc_native.AngleUnit
    exact: str | None  # python-flint (scripts/probe ref); `re+imi` for ∠; None: nmm
    id: str


_RAD = calc_native.AngleUnit.RAD
_DEG = calc_native.AngleUnit.DEG
_GRAD = calc_native.AngleUnit.GRAD

# An angle past Boost's line (1/eps) or BigReal's (10^72), within 1 ulp of its nearest double
# (#260). Its own test: the golden table compares at pytest.approx and runs in RAD only.
TRIG_BIG_CASES = [
    TrigBigCase("sin(10^{48})", _RAD, "0.27023835482417744312", "sin-under-boost-line"),
    TrigBigCase("sin(15*10^{48})", _RAD, "-0.82091767775907908168", "sin-just-under-boost-line"),
    TrigBigCase("sin(16*10^{48})", _RAD, "0.944692846098718", "sin-just-past-boost-line"),
    TrigBigCase("sin(10^{50})", _RAD, "-0.7896724934293101", "sin-power-past-boost-line"),
    TrigBigCase("cos(10^{50})", _RAD, "-0.6135286082336635", "cos-power-past-boost-line"),
    TrigBigCase("tan(10^{50})", _RAD, "1.2870997095029704", "tan-power-past-boost-line"),
    TrigBigCase("sin(10^{50}+1)", _RAD, "-0.9429283912586987", "sin-sum-past-boost-line"),
    TrigBigCase("sin(2^{170})", _RAD, "0.996177670040572", "sin-power-of-two-past-boost-line"),
    TrigBigCase("sin(10^{60})", _RAD, "0.8303897652193427", "sin-power-under-the-line"),
    TrigBigCase("cos(10^{60})", _RAD, "-0.5571829482485667", "cos-power-under-the-line"),
    TrigBigCase("tan(10^{60})", _RAD, "-1.4903359261613562", "tan-power-under-the-line"),
    TrigBigCase("sin(-10^{60})", _RAD, "-0.8303897652193427", "sin-negative-under-the-line"),
    TrigBigCase(
        "sin(9007199254740993)", _RAD, "-0.903403988013353771620", "sin-int-just-past-2-53"
    ),
    TrigBigCase(
        "sin(1000000000000000001)", _RAD, "-0.436897018469352062040", "sin-int-ten-18-plus-one"
    ),
    TrigBigCase("cos(9223372036854775807)", _RAD, "0.847788007348018782808", "cos-int64-max"),
    TrigBigCase("tan(9007199254740995)", _RAD, "1.19100962391831810752", "tan-int-just-past-2-53"),
    TrigBigCase("sin(4611686018427387905)", _RAD, "-0.97830074185441864170", "sin-int-past-2-53"),
    TrigBigCase("sin(2^{62}+1)", _RAD, "-0.97830074185441864170", "sin-sum-past-2-53"),
    TrigBigCase("sin(-9223372036854775807-1)", _DEG, "-0.13917310096006544411", "sin-deg-i64-min"),
    TrigBigCase("sin(2^{150}*2^{150})", _RAD, "0.97726252106935677717", "sin-power-product"),
    TrigBigCase("sin(2^{150}*2^{150})", _DEG, "0.69465837045899728666", "sin-deg-power-product"),
    TrigBigCase("sin(2^{300})", _RAD, "0.97726252106935677717", "sin-power-of-two-300"),
    TrigBigCase("sin(2^{300})", _DEG, "0.69465837045899728666", "sin-deg-power-of-two-300"),
    TrigBigCase("sin(10^{20})", _RAD, "-0.64525128526578084421", "sin-power-of-ten-20"),
    TrigBigCase(
        "\\sum_{n=1}^{2} sin(n*10^{23})",
        _RAD,
        "-0.298718169579689294583",
        "closed-sum-slope-ten-23",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{2} sin(n*10^{60})",
        _RAD,
        "-0.0949682699413542625861",
        "closed-sum-slope-ten-60",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sin(n/10^{20})",
        _DEG,
        "1.04719755119659774615e-21",
        "closed-sum-deg-slope-past-period-cap",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sin(360*n+1/10^{20})",
        _DEG,
        "5.235987755982988730771072305465838140328e-22",
        "closed-sum-deg-full-turn-slope",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sin(720*n+1/10^{20})",
        _DEG,
        "5.235987755982988730771072305465838140328e-22",
        "closed-sum-deg-two-turn-slope",
    ),
    TrigBigCase(
        "\\sum_{n=10^{20}}^{10^{20}+2} sin(1/n)",
        _RAD,
        "2.99999999999999999997e-20",
        "brute-sum-nonlinear-past-int64",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{10^{20}} sin(n)",
        _RAD,
        "-0.1066010043178043098734673759183759843758",
        "closed-sum-past-int64-keeps-bigreal-digits",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{10^{400}} sin(n)",
        _RAD,
        "0.4654436481803526369435329775948285301004660",
        "closed-sum-past-bigreal-digits-keeps-its-digits",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{10^{20}} sin(n+1e20)",
        _RAD,
        "0.3757702561828417674018913981127910512384",
        "closed-sum-bigint-literal-phase",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{100000000} sin(n+2^{64})",
        _RAD,
        "-1.709137147306997118630719",
        "closed-sum-power-phase",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{100000000} sin(n+100!)",
        _RAD,
        "-1.717570378255430481781233",
        "closed-sum-factorial-phase",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{5} sin(2^{200})", _RAD, "-2.3944889985346761", "closed-sum-constant-2-200"
    ),
    TrigBigCase(
        "\\sum_{n=1}^{100000000} sin(n+nCr(100,50))",
        _RAD,
        "1.1329224066028709241",
        "closed-sum-call-phase",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sqrt(2)*sin(n+sqrt(2)*1e200)", _RAD, None, "closed-sum-phase-past-bigreal"
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sqrt(3)*sin((10^{20}+π*10^{20})*n)",
        _GRAD,
        "-0.85098148603190424512906820974",
        "closed-sum-bigreal-slope",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{1000000000000} sin(π*n^{2}+1)",
        _RAD,
        "0",
        "sum-of-sin-square-phase-1-362",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sin(ln(1)*√(10^{60}+1)*n+1)",
        _RAD,
        "2.524412954423689519957507",
        "closed-sum-zero-bigreal-slope",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{3} sin(n+10^{19})",
        _DEG,
        "-2.934144848966704819964766",
        "closed-sum-deg-phase-past-int64",
    ),
    TrigBigCase(
        "\\sum_{n=1}^{9223372036854775806} sin(180*n+e)",
        _DEG,
        "0",
        "sum-of-sin-half-turns-deg-phase-e-362",
    ),
    TrigBigCase("sin(360*2e0^{250})", _DEG, "0", "sin-deg-whole-turns-past-boost-line"),
    TrigBigCase("sin(360*2e0^{100})", _DEG, "0", "sin-deg-whole-turns"),
    TrigBigCase("sin(10^{60}/7)", _RAD, "0.9343477830937441", "sin-fraction-under-the-line"),
    TrigBigCase("sin(3^{40})", _RAD, "-0.60798103853538672651", "sin-past-int64"),
    TrigBigCase("sin(10^{75})", _RAD, "0.989151225168429", "sin-power-past-the-line"),
    TrigBigCase("sin 10^{75}", _RAD, "0.989151225168429", "sin-infix-power-past-the-line"),
    TrigBigCase("tan(10^{75})", _RAD, "6.733462483624116", "tan-power-past-the-line"),
    TrigBigCase("cos(2^{300})", _RAD, "0.21203293355789096", "cos-power-of-two-past-the-line"),
    TrigBigCase("sin(100!)", _RAD, "-0.17160643349242555", "sin-factorial-past-the-line"),
    TrigBigCase("sin(10^{400})", _RAD, "-0.9985382319830978", "sin-power-past-double-range"),
    TrigBigCase("sin(-(10^{400}))", _RAD, "0.9985382319830978", "sin-negated-power"),
    TrigBigCase("cos(10^{400})", _RAD, "-0.054049970102390585", "cos-power-past-double-range"),
    TrigBigCase("sin((-10)^{401})", _RAD, "-0.5147904595528803", "sin-negative-base-odd-power"),
    TrigBigCase("sin(1e400)", _RAD, "-0.9985382319830978", "sin-literal-held-whole"),
    TrigBigCase(
        "sin(10^{100}+1)",
        _RAD,
        "-0.98214967290998629098908424008856927237133020712240",
        "sin-sum-past-bigreal-digits",
    ),
    TrigBigCase(
        "∠(3*10^{80})",
        _RAD,
        "-0.98560835547576726008627390174542785430663725409424"
        "-0.16904487456398552878505703992406728889722572584319i",
        "polar-product-past-bigreal-digits",
    ),
    TrigBigCase("sin(10^{50})", _DEG, "-0.98480775301220805937", "sin-deg-under-the-line"),
    TrigBigCase("sin(10^{60})", _DEG, "-0.984807753012208", "sin-deg-power"),
    TrigBigCase("sin(10^{60}+90)", _DEG, "0.17364817766693036", "sin-deg-sum"),
    TrigBigCase("sin(10^{400})", _DEG, "-0.984807753012208", "sin-deg-power-past-the-line"),
    TrigBigCase("cos(10^{400})", _DEG, "0.17364817766693036", "cos-deg-power-past-the-line"),
    TrigBigCase("sin(10^{10^{7}})", _DEG, "-0.984807753012208", "sin-deg-power-past-bit-bound"),
    TrigBigCase(
        "sin(1" + "0" * 400 + "e-1)",
        _DEG,
        "-0.98480775301220805937",
        "sin-deg-whole-literal-negative-exponent",
    ),
    TrigBigCase("sin(1" + "0" * 80 + ".5)", _DEG, None, "sin-deg-fractional-literal-past-the-line"),
    TrigBigCase("sin(1e5000)", _DEG, None, "sin-deg-literal-past-bit-bound"),
    TrigBigCase(
        "sin(10^{100}+1)",
        _DEG,
        "-0.98162718344766395349650489981814081931825330462947",
        "sin-deg-sum-past-the-line",
    ),
    TrigBigCase("sin(10^{60}+100)", _GRAD, "1", "sin-grad-sum"),
    TrigBigCase("∠(10^{60})", _RAD, "-0.5571829482485667+0.8303897652193427i", "polar-power"),
    TrigBigCase(
        "∠(10^{400})",
        _RAD,
        "-0.054049970102390581728-0.99853823198309772292i",
        "polar-power-past-the-line",
    ),
    TrigBigCase("∠(10^{60})", _DEG, "0.17364817766693036-0.984807753012208i", "polar-deg-power"),
    TrigBigCase(
        "∠(10^{400})", _DEG, "0.17364817766693036-0.984807753012208i", "polar-deg-past-the-line"
    ),
]


def _trig_parts(out: object) -> list[Decimal]:
    if isinstance(out, calc_native.BigComplex):
        return list(_split_bigcomplex_text(calc_native.decimal_text(out, 100)))
    assert isinstance(out, calc_native.BigReal), type(out).__name__
    return [Decimal(calc_native.decimal_text(out, 100))]


@pytest.mark.parametrize("case", [param(c, id=c.id) for c in TRIG_BIG_CASES])
def test_trig_big_argument(case: TrigBigCase) -> None:
    from tcalc.errors import Error

    if case.exact is None:
        with pytest.raises(Error, match="needs multiprecision mode"):
            _eval_unit(case.expr, case.unit)
        return
    out = _eval_unit(case.expr, case.unit)
    wants = (
        list(_split_bigcomplex_text(case.exact))
        if case.exact.endswith("i")
        else [Decimal(case.exact)]
    )
    for got, want in zip(_trig_parts(out), wants, strict=True):
        assert abs(got - want) <= Decimal(math.ulp(float(want))), (got, want)


@pytest.mark.parametrize(
    ("lines", "exact", "expected"),
    [
        param(["x = 30", "sin(x)"], True, (1, 2), id="deg-var-rational-stays-exact"),
        param(["x = 30.5", "sin(x)"], False, 0.5075383629607041, id="deg-var-nonrational-float"),
    ],
)
def test_trig_deg_through_variable(lines, exact: bool, expected) -> None:
    """The degree path reads the evaluated operand, so a variable reaches it too."""
    out = _ev_multi(lines, unit=calc_native.AngleUnit.DEG)
    if exact:
        assert isinstance(out, calc_native.Rational)
        assert (out.numerator, out.denominator) == expected
        return
    assert isinstance(out, float)
    assert out == expected


@pytest.mark.parametrize(
    ("expr", "unit"),
    [
        param("tan(90)", calc_native.AngleUnit.DEG, id="tan-pole-deg"),
        param("tan(10^{20}+170)", calc_native.AngleUnit.DEG, id="tan-pole-deg-bigreal"),
        param(r"tan(\frac{π}{2})", calc_native.AngleUnit.RAD, id="tan-pole-rad"),
    ],
)
def test_tan_pole_raises(expr: str, unit: calc_native.AngleUnit) -> None:
    """tan is undefined at an odd quarter turn. Answering 1.633e16 for it is a wrong answer."""
    from tcalc.errors import Error

    with pytest.raises(Error, match="Math Error"):
        _eval_unit(expr, unit)


@pytest.mark.parametrize(
    ("expr", "expected_type", "real", "imag"),
    [
        # The golden table's complex rows go through pytest.approx, which accepts the
        # 6.123e-17 real part the old numeric path left in exp(log(i)). These two assert the
        # residue is gone, so they need exact equality and cannot live there.
        param("e^{ln(i)}", complex, 0.0, 1.0, id="log-inverse-imaginary-unit-exact"),
        param("e^{ln(2+3i)}", complex, 2.0, 3.0, id="log-inverse-complex-exact"),
        # A coefficient or a sum in the exponent is a different class and stays numeric. The
        # golden table's "float" branch accepts an int too, so it cannot pin that either.
        # Through exp the value is exp of the exponent's double, 0 ulp from it (2026-12-05,
        # docs/superpowers/findings/e-power.md); the double e no longer cancels its error.
        param("e^{2ln(3)}", float, 9.000000000000002, None, id="log-inverse-declines-coefficient"),
        param("e^{ln(2)+ln(3)}", float, 6.0, None, id="log-inverse-declines-sum"),
        # A wrapped base or log base keeps the identity (#241).
        param("(e)^{ln(5)}", int, 5, None, id="log-inverse-wrapped-e-exact"),
        param("(10)^{log(5)}", int, 5, None, id="log-inverse-wrapped-ten-exact"),
        param("(e)^{log_{e}(5)}", int, 5, None, id="log-inverse-wrapped-explicit-e-exact"),
        param("(10)^{log_{10}(5)}", int, 5, None, id="log-inverse-wrapped-explicit-ten-exact"),
        param("log_{(e)}(e^{5})", int, 5, None, id="log-of-power-wrapped-subscript-exact"),
        param("log_{e}((e)^{5})", int, 5, None, id="log-of-power-wrapped-base-exact"),
        param("log_{(2)}(2^{62})", int, 62, None, id="log-of-power-wrapped-two-exact"),
    ],
)
def test_log_inverse_exactness_the_golden_table_cannot_pin(
    expr: str, expected_type: type, real: float, imag: float | None
) -> None:
    """Exact equality, no approx: for the complex rows the claim is that the imaginary or real
    residue is exactly zero, and for the declines it is that the result is still a float rather
    than the logarithm's own operand."""
    out = _eval(expr)
    assert type(out) is expected_type
    assert (out.real if imag is not None else out) == real
    if imag is not None:
        assert out.imag == imag
