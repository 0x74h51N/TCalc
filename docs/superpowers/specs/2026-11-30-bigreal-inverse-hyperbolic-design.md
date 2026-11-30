# BigReal and BigComplex arms for inverse trig, hyperbolic, cube root and ∠

Issue #229, milestone First release. #240 waits for it (`docs/superpowers/specs/2026-11-30-int64-next-to-complex-design.md`, on `fix/int64-next-to-complex`). Measured on 2026-11-30 on master 7c4d714; the measurements are in `docs/superpowers/findings/bigreal-domain.md`.

## The bug

`atan`, `asin`, `acos`, `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `cbrt` and `∠` (`polar`) have no BigReal and no BigComplex kernel (`calc/pub/calculator.hpp`). So `coerce` demotes a BigReal a double holds to a double (#257), and rejects one past double's range and every BigComplex with `unsupported operand type`. The same input works in `sqrt`, `exp`, `ln`, `sin`, `cos` and `tan`, which have both arms.

Cases in RAD; Expected from python-flint, 20 digits; on the branch cut the upper side, as the double arm takes it (`asin(2)` is `1.5707963267948966+1.3169578969248166i`):

Input | Expected | Now (7c4d714)
--- | --- | ---
atan(10^{400}) | 1.5707963267948966192 | unsupported operand type for atan
atan(1/10^{400}) | 1.0000000000000000000e-400 | unsupported operand type for atan
asin(1/10^{400}) | 1.0000000000000000000e-400 | unsupported operand type for asin
sinh(1/10^{400}) | 1.0000000000000000000e-400 | unsupported operand type for sinh
cosh(1/10^{400}) | 1.0000000000000000000 | unsupported operand type for cosh
tanh(10^{400}) | 1.0000000000000000000 | unsupported operand type for tanh
asinh(10^{400}) | 921.72718437817821892 | unsupported operand type for asinh
acosh(10^{400}) | 921.72718437817821892 | unsupported operand type for acosh
atanh(1/10^{400}) | 1.0000000000000000000e-400 | unsupported operand type for atanh
cbrt(10^{400}) | 2.1544346900318837218e+133 | unsupported operand type for cbrt
cbrt(10^{60}) | 1.0000000000000000000e+20 | float 1.0000000000000002e+20
asinh(3^{40}) | 44.637638727284332965 | float 44.63763872728433
asin((1/2)^{1030}) | 8.6916947597937554027e-311 | unsupported operand type for asin
asin((1/2)^{1100}) | 7.3621518290228626754e-332 | unsupported operand type for asin
asin(10^{400}) | 1.5707963267948966192+921.72718437817821892i | unsupported operand type for asin
acos(10^{400}) | -921.72718437817821892i | unsupported operand type for acos
acosh(-10^{400}) | 921.72718437817821892+3.1415926535897932385i | unsupported operand type for acosh
atanh(10^{400}) | 1.0000000000000000000e-400+1.5707963267948966192i | unsupported operand type for atanh
asin(10^{400}+0i) | 1.5707963267948966192+921.72718437817821892i | unsupported operand type for asin
∠(3^{40}) | -0.79395154561310137945-0.60798103853538672651i | complex -0.597386357173404+0.8019535773740835i

`asin((1/2)^{1030})` is a BigReal a double holds only as a subnormal, and `(1/2)^{1100}` not at all; both are rejected rather than demoted. `∠(3^{40})` is a wrong answer, not an error: the angle loses its last digits as a double, and the sine of an angle past $10^{19}$ reads them.

Off the cut, a BigComplex with a nonzero imaginary part (RAD; Now is the branch before the Kahan task, master gives `unsupported operand type`):

Input | Expected | Now (e0fcce5)
--- | --- | ---
asin(10^{20}+i) | 1.5707963267948966192+46.744849040440858990i | imaginary part wrong from the 11th digit
asin(10^{30}+i) | 1.5707963267948966192+69.770699970381315830i | nan+infi
asinh(-10^{400}+i) | -921.72718437817821892+1.0000000000000000000e-400i | -inf
tanh(10^{20}+i) | 1 | nan
asinh(0-2i) | 1.3169578969248167086-1.5707963267948966192i | -1.3169578969248167086-1.5707963267948966192i

In DEG the inverse trig rows scale by $180/\pi$, the complex part too, as `asin(2)` in DEG is `90+75.4561292902169i`:

Input | Expected | Now (7c4d714)
--- | --- | ---
atan(10^{400}) | 90.000000000000000000 | unsupported operand type for atan
asin(10^{400}) | 90.000000000000000000+52811.077527346274630i | unsupported operand type for asin

A double argument whose double result overflows: `promote_range` (`eval/eval.cpp`) runs an op again in BigReal or BigComplex when its double or Complex result escapes the range, and only an op with that arm. `exp(1000)` takes it today; `sinh` and `cosh` will:

Input | Expected | Now (7c4d714)
--- | --- | ---
sinh(1000) | 9.8503555700852349694e+433 | float inf
cosh(1000) | 9.8503555700852349694e+433 | float inf
sinh(1000+i) | 5.3221698281381264014e+433+8.2887884022675714880e+433i | complex inf+infj

## Approaches

- A. A BigReal and a BigComplex kernel for each op, on Boost's functions, the way `sin`, `sqrt` and `ln` have theirs. Chosen. Boost's functions are right to 49 to 80 digits in BigReal and 32 to 50 in BigComplex (findings).
- B. Derive them from the arms that exist (`asinh(x) = ln(x+sqrt(x^2+1))`, `atanh` from `ln`). Rejected: the difference loses digits near 0, and Boost has the functions.
- C. A BigReal arm only past double's range, the demotion kept below it. Rejected: `asinh(3^{40})` and `∠(3^{40})` would stay at 16 digits or wrong, and no other op splits its BigReal arm that way.

## The design

- Kernels in `Calculator`, beside the double and Complex ones in `calc/trig.cpp`:
  - `atan`, `asin`, `acos`: `BigReal f(const BigReal &, AngleUnit)` and `BigComplex f(const BigComplex &, AngleUnit)`, the result through the existing BigReal and BigComplex `from_radians`.
  - `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`: `BigReal f(const BigReal &)` and `BigComplex f(const BigComplex &)`.
  - `cbrt`: `BigReal cbrt(const BigReal &)`, Boost.Math's `cbrt`. No complex arm, as today.
  - `polar`: `BigComplex polar(const BigReal &, AngleUnit)` and `BigComplex polar(const BigComplex &, AngleUnit)`, as the double ones (`std::polar`, `exp(i·t)`), the angle through the existing `to_radians`.
- On the branch cut Boost's BigComplex functions are not used. A BigComplex with a zero imaginary part outside the real domain (where the domain rule sends a BigReal, `asin(10^{400})`, and a typed `10^{400}+0i`) gets each part from the BigReal functions, by the identities of the cut's upper side:
  - `asin(x)` is `sgn(x)·π/2 + i·acosh|x|`
  - `acos(x)` is `(x > 0 ? 0 : π) - i·acosh|x|`
  - `acosh(x)` is `i·acos(x)` for $|x| \le 1$ and `acosh|x| + iπ` for $x < -1$
  - `atanh(x)` is `atanh(1/x) + i·π/2`

  Boost takes the lower side of the cut for `asin` and `acos` (`asin(2)` is `1.5707963-1.3169579i`), and its `atanh(10^{400})` has real part `-5.47e-48` for `1e-400`, every digit lost to a difference. Boost.Math's complex functions, which keep the side, do not compile on multiprecision types (`std::fabs`). Findings.
- Off the cut Boost's BigComplex inverse functions are not used either. Boost 1.83 computes them by the textbook formulas (`asinh(z) = log(z + sqrt(z^2+1))`, `atanh` from `log(1+z) - log(1-z)`), which cancel for a large or negative real part, and its `tanh` returns `nan` where it means `±1` (a missing `return`). Measured on a grid against python-flint, every one of them loses all digits somewhere; Kahan's formulas ("Branch Cuts for Complex Elementary Functions") keep 49 digits on the same grid (findings). So, for a nonzero imaginary part:
  - `asin`, `acos`, `acosh`, `atanh`: Kahan's formulas, built on the complex `sqrt` and the real `atan2`, `asinh` and `log1p`
  - `asinh(z)` is `-i·asin(iz)`, `atan(z)` is `-i·atanh(iz)`
  - `tanh`: Boost's own formula with the return its infinite branch lacks
  - `sinh`, `cosh` and `polar` stay on Boost, which is right there
- `asinh` has its cut on the imaginary axis, where Boost and Kahan both take the side opposite the double arm (`asinh(0-2i)` is `-1.3169578969248167-1.5707963267948966i`, the double arm `1.3169578969248166-1.5707963267948966i`): a zero real part with $|y| > 1$ takes `acosh|y| + i·sgn(y)·π/2`, as the double arm does. `atan`'s cut already agrees.
- The ops table derives the new arms from the signatures; no row changes. The domain rows of `asin`, `acos`, `acosh` and `atanh` already have a BigReal reading (`promote_complex`'s `on_big`), so a BigReal outside the domain goes to BigComplex, as `sqrt(-10^{400})` does.
- The `static_assert` that `Cbrt` has no Big arm (`parser/pub/ops.hpp`) goes: its premise is what this changes.
- At a pole the type moves with the arm: `atanh(1)` is `complex (inf+0j)` on master and `BigComplex inf` here, since `promote_range` reruns the escaped Complex in the new BigCx arm; both show `inf`.
- A BigReal argument now runs in BigReal and its result is a BigReal; an Int64, Rational or double argument keeps its arm and its type, unless its double result overflows: then `promote_range` reruns it in the new arm, as it does for `exp`. No code for it; the arm is what turns it on.

## Tests

- The RAD cases above, red first, as rows of `test_native_eval_golden` in `tests/py/e2e/test_eval_e2e.py`, which already takes BigReal and BigComplex rows; the DEG ones in the native kernel tables, since that test runs in RAD and the unit reaches the kernel unchanged.
- Each new kernel in the native trig tests (`src/native/tests/unit/test_trig.cpp`), in one typed table of the same signature, against python-flint values at 50 digits, with a tolerance the findings measured (49 digits for the real kernels; the BigComplex ones measured per part).
- Rows that pin today's demotion move, since the BigReal now has an arm:
  - e2e, `test_native_eval_golden`: `atan-of-power-past-i64`, `asin-of-tiny-power`, `acos-of-tiny-power`, `sinh-of-tiny-quotient`, `cosh-of-tiny-quotient`, `tanh-of-power-past-i64`, `asinh-of-sum-past-i64`, `acosh-of-power-past-i64`, `atanh-of-tiny-quotient`, `cbrt-of-power-past-i64`, `atan-of-wide-intdiv`, `atan-of-bigreal-literal`, `atan-of-bigreal-zero` become BigReal rows.
  - e2e, `test_raises_math_error`: `atan-of-bigreal-past-double`, `cbrt-of-bigreal-past-double`, `asin-of-bigreal-subnormal-in-double`, `asin-of-bigreal-zero-in-double` become value rows.
  - native, `test_eval.cpp`: `atan(3^40 in BigReal)`, `asin(3^-40 in BigReal)`, `cbrt(3^42 in BigReal)` run the BigReal arm; `sinh(1000+i) keeps its Complex` and `atan(1e400 in BigReal) has no arm to run on` change with it.

## Not in this spec

- A huge angle: the BigReal `sin` and `cos` reduce an angle right to 25 digits up to `10^{48}` (RAD, against python-flint) and give `0` from `10^{60}`; `sin(10^{400})` is `BigReal 0` in RAD and in DEG, where python-flint gives `-0.99853823198309772292` (RAD) and `-0.98480775301220805937` (DEG). `∠` of a BigReal reads them, so `∠(10^{400})` (`-0.054049970102390581728-0.99853823198309772292i` in RAD) inherits that. That is #260 (Boost's `eval_sin` returns 0 once the angle holds more than $1/\varepsilon$ half turns); its `∠` row is in its comment.
- A result past BigReal's range: BigReal's largest value is `1e+288230376151711744`, so `sinh` and `cosh` of a BigReal past about `6.6e17` overflow it. `sinh(3^{40})` (python-flint `4.4400666436619268622e+5280007021694189188`) is `float inf` today and becomes `BigReal inf`, as `exp(3^{40})` is `BigReal inf` on master. No issue covers it yet.
- Speed: only a BigReal argument runs slower. The plan measures one BigReal call per op against today's double.
- An Int64 past $2^{53}$ beside a complex: #240, after this.
