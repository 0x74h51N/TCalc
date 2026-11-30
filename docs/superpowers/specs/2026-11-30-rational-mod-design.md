# mod of exact operands

Issue #262, milestone 22 (First release). Built on `fix/integer-under-guard-digits` (#288, PR #292), whose BigReal `trunc_div` this extends. Measured on 2026-11-30 with `scripts/native_probe eval` (tokenize and evaluate, no binding) on origin/master 0e4dc40 and on that branch, with the same results; the expected values from Python's `fractions`.

## The bug

`mod` has a double and a BigReal kernel and no Rational one (`calc/pub/calculator.hpp`). `coerce` turns two Rationals into doubles before the kernel (`native_probe promote mod rat:7/2 rat:1/3`: `float float 3.5 0.3333333333333333`), so a fraction loses its exact value, and an integer past 2^53 loses its last digits. A decimal literal is a Rational (`3.5` is `7/2`, `0.1` is `1/10`), so it takes the same path. `intdiv` already has a Rational arm (`calc/arithmetic.cpp`, `Calculator::intdiv(const Rational &, const Rational &)`): `intdiv(7/2,1/3)` is `10`.

## Approaches

- A. A Rational `mod` kernel beside the Rational `intdiv`, on one truncated division of two Rationals. Chosen; below.
- B. A rule in the exact rule table (`eval/exact.cpp`). Rejected: the kernel arms are how an op gets an exact arm, and the table reads the arms from the kernel signatures; a rule would be a second mechanism for the same thing.
- C. Compute the remainder of two Rationals in BigReal. Rejected: `1/3` has no exact BigReal, so `mod(7/2,1/3)` would still not be `1/6`.

## The design

- `BigDivRem` (`calc/internal/helpers.hpp`) becomes `template <class T> struct DivRem { T quot; T rem; };`, and `trunc_div(const BigReal &, const BigReal &)` returns `DivRem<BigReal>`; no second struct for the same pair.
- `calc_detail::trunc_div(const Rational &a, const Rational &b)` returns `DivRem<WideRational>`: the quotient truncated toward zero (int256 division of the quotient's numerator by its denominator, as `intdiv` does today) and the remainder `a - b*q`. It goes after `widen` and `narrow`, which it uses. No snap and no remainder fix-up: the BigReal one needs them for noise, an exact division has none.
- `Rational Calculator::mod(const Rational &a, const Rational &b) const` in `calc/arithmetic.cpp`: `require_nonzero(b.frac)`, then the remainder through `narrow`; a remainder past int64 is the math error.
- `Calculator::intdiv(const Rational &, const Rational &)` takes its quotient from the same helper; its results do not change (`intdiv(7/2,1/3)` `10`, `intdiv(7/2,0)` Math error).
- An Int64 operand reaches the Rational arm (`coerce` lifts it), so `mod` of two integers becomes exact too: `mod(7,3)` is `Rational 1`, not `float 1.0`.
- The `Mod` row in `parser/pub/ops.hpp` gets `retry_in_big`, as `IntDiv` has: a remainder past int64 is computed by the BigReal kernel, right to its 50 digits. `Trait::ExactZero` stays for the double arm.
- The remainder has the sign of the dividend, as the double (`fmod`) and BigReal arms give it today.

## Cases

Input | Expected | Now (0e4dc40)
--- | --- | ---
mod(7/2,1/3) | 1/6 | 0.16666666666666685
mod(5/3,1/4) | 1/6 | 0.16666666666666674
mod(3.5,1/3) | 1/6 | 0.16666666666666685
mod(1/3,0.1) | 1/30 | 0.0333333333333333
mod(-7/2,1/3) | -1/6 | -0.16666666666666685
mod(7/2,-1/3) | 1/6 | 0.16666666666666685
mod(-7/2,-1/3) | -1/6 | -0.16666666666666685
mod(3,1/2) | 0 | 0.0
mod(0,1/3) | 0 | 0.0
mod(9223372036854775807,1/2) | 0 | 0.0
mod(10^{18}+1/3,7) | 4/3 | 1
mod(9223372036854775807/2,1/3) | 1/6 | 1.4210854715202004e-14
mod(9007199254740993,2) | 1 | 0
mod(1000000000000000001,7) | 2 | 1
mod(-7,3) | -1 | -1.0
mod(7/2,0) | Math error | Math error
intdiv(7/2,1/3) | 10 | 10

A remainder whose denominator is past int64 retries in BigReal; Expected is its value at 20 digits:

Input | Exact | Expected | Now (0e4dc40)
--- | --- | --- | ---
mod(1/3,1/9223372036854775807) | 1/27670116110564327421 | 3.6140072416183481138e-20 | 0
mod(1/4000000007,1/4000000009) | 2/16000000064000000063 | 1.2499999950000000151e-19 | 1.250000186514102e-19

## Not in this spec

- A double operand: `mod(1e-3,1/3)` keeps the double arm (`1e-3` is a double literal).
- `mod` and `intdiv` of a BigReal past `10^{72}` (#291).

## Tests

- Three golden rows of `test_eval_e2e.py` reach the double arm through integers today (the golden `float` branch would also accept a Rational, so they would not go red, only stop testing that arm): `mod-exact-division-stays-float` (`mod(93,3)`), `mod-exact-division-large-divisor` (`mod(93,31)`), `mod-remainder-stays-float` (`mod(92,3)`). They guard `Trait::ExactZero` on the double arm (an exact zero is not an underflow, so it is not promoted). They move to a double operand, which keeps that arm: `mod(9.3e1,3)` is `float 0.0`, `mod(9.2e1,3)` is `float 2.0` (measured); and the integer rows join the Rational ones.
- The rows above, red first, in `tests/py/e2e/test_eval_e2e.py`: the exact ones in the golden table as `Rational`, the two retry rows as BigReal at their 20 digits.
- The Rational `mod` in a native table of `src/native/tests/unit/test_rational.cpp`, where the Rational kernels are tested, red first: one exact fraction, a negative dividend, a negative divisor, both negative, an integer past 2^53, a quotient past int64, a divisor over the dividend; a zero divisor and a remainder past int64 throw. The Rational `trunc_div` is read through `mod` (its remainder) and the existing `intdiv` rows (its quotient).
- The existing `intdiv` rows stay green.
