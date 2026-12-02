# macOS regressions

## Overview

Some native paths compute in long double and round to double once at the end. On x86-64 Linux long double has a 64-bit mantissa, 11 bits more than double, and those extra bits are what make these paths exact or correctly rounded. On arm64 macOS long double is the same type as double, so the same code runs in plain double there and keeps the errors of the double path.

Nothing in this file was measured on macOS. Each macOS value is the same code with long double replaced by double, run on Linux (a throwaway C++ build, `g++ -O2`, 2026-12-02, master e0c7c67), which is what macOS runs. Expected is python-flint's value rounded to double. The Linux values are TCalc's own results (`scripts/probe eval`).

## Summary

| Regression | Issue | Linux | macOS | State |
|---|---|---|---|---|
| [Real root at an integer degree](#real-root-at-an-integer-degree) | #271 | at most 1 ulp | up to 99 ulp | In the code |
| [Complex power of a negative base](#complex-power-of-a-negative-base) | #231 | at most 1 ulp | up to 3 ulp | In the code |
| [ln and log of a fraction near 1](#ln-and-log-of-a-fraction-near-1) | #278 | 0 ulp | up to 2 ulp | In the code |
| [Complex root at an integer degree](#complex-root-at-an-integer-degree) | #223, #225 | 16 of 16 right | 13 of 16 right | Avoided: BigComplex kept |
| [Correctly rounded fractional power](#correctly-rounded-fractional-power) | #275 | 0.8 % to BigReal | most to BigReal | Planned in #275 |

## Real root at an integer degree

| Input | Expected | Linux | macOS |
|---|---|---|---|
| (1.7e288)⌄(-3) | 8.378836055370968e-97 | 8.378836055370968e-97 | 8.37883605537107e-97 (98 ulp) |
| (1.7e260)⌄(-3) | 1.8051655059781122e-87 | 1.8051655059781122e-87 | 1.8051655059781323e-87 (90 ulp) |
| (1e300)⌄(-3) | 1e-100 | 1e-100 | 1.0000000000000126e-100 (99 ulp) |
| 1700000000000000⌄7 | 149.8919872071562 | 149.8919872071562 | 149.89198720715618 (1 ulp) |

newton_root(double, int) in src/native/lib/calc/transcendental.cpp. For a base whose binary exponent is above 8 in size, the root is refined by Newton on z^n - x in long double. The large double errors are all at a negative degree.

Scan of 1.7e-300 to 1.7e300 at degrees -5, -3, 3, 4, 5, 7, 9, 13: 226 roots differ between the two; in double 16 are 2 ulp or more off, the worst 98 ulp, all at degree -3; (1e300)⌄(-3), outside the scan, is 99 ulp.

Source: [real-root.md](real-root.md).

## Complex power of a negative base

| Input | Expected | Linux | macOS |
|---|---|---|---|
| (-7)^(23/42) | -0.4326146569053654+2.870210710022184i | -0.4326146569053653+2.8702107100221834i (1 ulp) | -0.4326146569053652+2.8702107100221834i (3 ulp) |
| (-29)^(19/30) | -3.431616114898281+7.707535987983855i | -3.4316161148982807+7.707535987983854i (1 ulp) | -3.43161611489828+7.707535987983853i (3 ulp) |
| (-28)^(23/54) | 0.9533915889085836+4.022675422358615i | 0.9533915889085834+4.022675422358614i (1 ulp) | 0.9533915889085832+4.022675422358614i (3 ulp) |

principal_power in src/native/lib/calc/arithmetic.cpp. The magnitude and the angle are computed in long double, and each part is rounded to double once.

Scan of bases -2 to -31 at p/q with an even q up to 60: 11190 powers; long double at most 1 ulp, double 650 of them at 2 ulp or more.

Source: [fractional-exponent.md](fractional-exponent.md).

## ln and log of a fraction near 1

| Input | Expected | Linux | macOS |
|---|---|---|---|
| log(11/19) | -0.23736091579460392 | -0.23736091579460392 | -0.23736091579460386 (2 ulp) |
| log(43/25) | 0.23552844690754893 | 0.23552844690754893 | 0.23552844690754887 (2 ulp) |
| log(68/39) | 0.24144430567973713 | 0.24144430567973713 | 0.24144430567973707 (2 ulp) |
| log(9007199254740879/9007199254740881) | -9.64327466553299e-17 | -9.64327466553299e-17 | -9.643274665532993e-17 (2 ulp) |
| log(-1) | 1.3643763538418414i | 1.3643763538418414i | 1.3643763538418412i (1 ulp) |

log_fraction in src/native/lib/calc/internal/helpers.hpp, used by ln and log of a fraction ([the #278 spec](../specs/2026-12-01-log-near-one-design.md)). For a fraction n/d between 1/2 and 2, the log is log1pl on (n - d)/d in long double, outside it logl; log in base ten multiplies by log10(e), at any other base it divides by the base's log, in long double before the one rounding.

The imaginary part of a negative's log, π times log10(e) in long double, is 1.3643763538418414 on Linux; in double it is 1.3643763538418412, the value TCalc gives for every negative today, so macOS keeps today's 1 ulp there (python: `math.pi * 0.4342944819032518`).

On the 1890 fractions of the band: Linux 0 ulp on every row. macOS 20 log rows at 2 ulp (all listed in the spec), and 106 ln rows and 111 log rows 1 ulp worse than the cast path TCalc uses today.

Source: [log-near-one.md](log-near-one.md).

## Complex root at an integer degree

| Input | Expected | Linux | macOS |
|---|---|---|---|
| (-8)⌄3 | 1+1.7320508075688772i | 1+1.7320508075688772i | 0.99999999999999989+1.7320508075688774i |
| (-1)⌄4 | 0.7071067811865476+0.7071067811865476i | 0.7071067811865476+0.7071067811865476i | 0.70710678118654757+0.70710678118654746i |
| (-16)⌄4 | 1.4142135623730951+1.4142135623730951i | 1.4142135623730951+1.4142135623730951i | 1.4142135623730951+1.4142135623730949i |

Not a regression in the code today: macOS is why it was avoided. Newton in complex long double gives 16 of 16 rows right at 268 ns on Linux and would give 13 of 16 on macOS, so the default kept Newton in BigComplex (16 of 16 on both, 14 µs). The Linux column is the long double Newton; TCalc's BigComplex result is the same. #275 plans the long double Newton as the default path, and the regression comes back with it.

Source: [complex-root.md](complex-root.md).

## Correctly rounded fractional power

| Measure | Linux | macOS |
|---|---|---|
| Error bound of the long double magnitude | 1 | 2048 times wider |
| Results flagged near a midpoint and recomputed in BigReal | 0.8 % | most |
| Cost of a result | 212 ns on the fast path | 6.8 µs on the BigReal path |

Planned for the multiprecision mode (#275). The fast path computes the magnitude in long double and checks whether the result is too close to the midpoint of two doubles; only those results are recomputed in BigReal. The macOS share was not measured; it follows from the bound.

Source: [fractional-exponent.md](fractional-exponent.md).
