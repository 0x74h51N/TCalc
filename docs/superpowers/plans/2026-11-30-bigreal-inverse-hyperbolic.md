# BigReal and BigComplex inverse trig, hyperbolic, cube root and ∠ Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `atan`, `asin`, `acos`, `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `cbrt` and `∠` take a BigReal and a BigComplex and give the value instead of an error or a demoted double (#229).

**Architecture:** One BigReal and one BigComplex kernel per op in `Calculator` (`calc/trig.cpp`, `cbrt` in `calc/transcendental.cpp`), on Boost's functions, the way `sin`, `sqrt` and `ln` have theirs. The ops table derives the arms from the signatures; `promote_complex` (`eval/eval.cpp:233`) already sends a BigReal outside the domain to the BigComplex kernel, and `promote_range` already reruns an overflowed double in the new arm. No eval or ops row changes.

**Tech Stack:** C++20, Boost.Multiprecision (`cpp_dec_float`, `cpp_complex_50`), Boost.Math, pybind11, pytest, python-flint for the expected values.

**Spec:** `docs/superpowers/specs/2026-11-30-bigreal-inverse-hyperbolic-design.md`

## Global Constraints

- Branch `feat/bigreal-arms-inverse-hyperbolic` from master 7c4d714.
- Expected values come from python-flint (`.venv/bin/python`), never from Boost or from TCalc's own output. The values below are already measured.
- On the branch cut the upper side, as the double arm takes it.
- No magic numbers in native code, named casts only, no em dash, comments say why.
- `make native-build` after every C++ change; never run clang-tidy.
- Every commit waits for the human agent's approval; `make cpp-format` and `make py-lint-fix` before it. Docs (spec, plan, findings) are committed last.

## Code flow today (master 7c4d714)

A unary call reaches its kernel through `apply` (`eval/eval.cpp:455-470`):

1. The arms come from the kernel signatures: the rows `unary_angle(OpId::Asin, TCALC_CALL(asin))` ... `unary(OpId::Cbrt, TCALC_CALL(cbrt))` (`parser/pub/ops.hpp:1175-1204`) read every `Calculator` overload, so a new `BigReal` or `BigComplex` overload is a new arm with no row edit. `static_assert(!has_arm(arms_of(OpId::Cbrt), Arm::Big))` (`ops.hpp:1403`) pins that `cbrt` has none.
2. `coerce` (`eval.cpp:302`): a BigComplex, or a BigReal beside a Complex, needs the BigCx arm or throws `unsupported operand type` (`:319-325`); a BigReal goes to the Big arm when the op has one (`:336-339`); without one it is demoted to double, and a BigReal a double cannot hold throws `unsupported operand type` (`:349-358`). That last branch is the bug: these ops take it today, and with a Big arm they stop reaching it.
3. `promote_complex` (`eval.cpp:233`): when the op's row has a domain rule (`with_domain` on `Asin`, `Acos`, `Acosh`, `Atanh`), a BigReal outside it is lifted to a BigComplex with a zero imaginary part (`:246-252`), and `coerce` runs again into the BigCx arm. So `asin(10^{400})` lands on `asin(const BigComplex &, AngleUnit)` with `imag == 0`: the cut identities go there.
4. The kernel runs (`ops::kernel_of(id)`); then `promote_range` (`eval.cpp:217`) reruns a double or Complex result that escaped the range in the Big or BigCx arm, only when the op has it (`widen_escaped`, `:195-215`). `sinh(1000)` and `sinh(1000+i)` reach the new arms this way with no code.

## Existing code each task builds on

- Kernels: the double and Complex ones sit in `calc/trig.cpp` (`polar` `:218-226`, `asin` ... `atanh` `:299-337`, `sinh` from `:279`); `cbrt(double)` in `calc/transcendental.cpp:107`. The new overloads go beside them, declared beside theirs in `calc/pub/calculator.hpp`.
- Angle conversion: `to_radians` and `from_radians` for `BigReal` and `BigComplex` in `calc/trig.cpp` (lines 108 to 145).
- The `BigReal sin(const BigReal &, AngleUnit)` (`trig.cpp:259`) and `BigComplex sin(const BigComplex &, AngleUnit)` (`:269`) kernels are the shape to copy; `BigReal sqrt` (`transcendental.cpp:176`) for the unitless ones.
- Native tests: `test_trig.cpp` has typed row structs (`OneLinerArg` `:49`, `ComplexArg` `:57`) and `approx_big` (`tests/internal/test_helpers.hpp:255`, the scaled template below it); the new tables follow them. `test_eval.cpp`'s `range_promotion_arm_cases` (`:568`) holds the arm rows this plan moves (`sinh(1000+i) keeps its Complex`, `atan(3^40 in BigReal) runs the double arm` and the two after it, near `:660`), and `apply :: atan(1e400 in BigReal) has no arm to run on` is at `:685`.
- e2e: `test_native_eval_golden` (`tests/py/e2e/test_eval_e2e.py:680`) already takes `"BigReal"` and `"BigComplex"` rows and pins them by a substring of `str(out)` and its sign (`sqrt-huge-negative-bigreal` is the shape). No new test function: every e2e case of this plan is a row there. It runs in RAD; DEG is pinned in the native tables, where the unit reaches the kernel the same way.
- A double or Rational argument keeps its float: already pinned by `asin-of-fractional-power` and `acos-of-fractional-power`, which stay as they are.

## Review Focus

- A BigReal inside the domain edge stays real: `asin(1-10^{-30})`, `acosh(1+10^{-30})`, Task 1 golden rows.
- A BigReal outside the domain goes to BigComplex on the upper side: Task 2 golden rows pin the imaginary part with its sign; DEG in Task 2's native cut table.
- A double argument whose result overflows widens: `sinh(1000)`, `cosh(1000)` in Task 1, `sinh(1000+i)` in Task 2.
- A negative BigReal under `cbrt` keeps its sign: Task 1 native row.
- A BigComplex with a zero imaginary part on the cut takes the upper side, not Boost's lower side: Task 2 native cut table.

### Task 1: BigReal kernels and the rows that pinned the demotion

**Files:**
- Modify: `src/native/lib/calc/pub/calculator.hpp`, `src/native/lib/calc/trig.cpp`, `src/native/lib/calc/transcendental.cpp` (`cbrt`), `src/native/lib/parser/pub/ops.hpp` (delete the `Cbrt` no-Big-arm `static_assert`)
- Test: `src/native/tests/unit/test_trig.cpp`, `src/native/tests/unit/test_eval.cpp`, `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Produces: `BigReal asin(const BigReal &a, AngleUnit unit) const`, same for `acos`, `atan`; `BigReal sinh(const BigReal &a) const`, same for `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `cbrt`; `BigComplex polar(const BigReal &a, AngleUnit unit) const`.

- [ ] **Step 1: Write the failing tests.**
  - `test_trig.cpp`: two typed tables (unit and unitless signature), the method a member pointer field cast to pin the BigReal overload, compared with the scaled `approx_big` template at `1e-48`. Input, then python-flint at 50 digits:
    - `atan` `12157665459056928801` RAD `1.5707963267948966191490690582400518512857641156815`
    - `asin` `0.5` RAD `0.52359877559829887307710723054658381403286156656252`; `asin` `0.5` DEG `30`
    - `acos` `0.5` RAD `1.0471975511965977461542144610931676280657231331250`
    - `sinh` `40` `117692633418509992.70394995537451740013025868098148`
    - `cosh` `40` `117692633418509992.70394995537451740437861293627307`
    - `tanh` `0.5` `0.46211715726000975850231848364367254873028928033011`
    - `asinh` `12157665459056928801` `44.637638727284332965227041598359204753976813821196`
    - `acosh` `12157665459056928801` `44.637638727284332965227041598359204753973431073345`
    - `atanh` `0.5` `0.54930614433405484569762261846126285232374527891137`
    - `cbrt` `1e400` `2.1544346900318837217592935665193504952593449421921e+133`; `cbrt` `-1e60` `-1e20`
    - One single case, its own signature: `polar(BigReal("12157665459056928801"), U::RAD)` is `-0.79395154561310137945025714164232995555222171688787` `-0.60798103853538672650605094618831138931943084400439`.
  - `test_eval.cpp`: `atan(3^40 in BigReal)`, `asin(3^-40 in BigReal)`, `cbrt(3^42 in BigReal)` expect `Arm::Big`, their comment saying an op with a BigReal arm runs it; `apply :: atan(1e400 in BigReal) has no arm to run on` becomes a row of the same arm table, `Arm::Big`.
  - `test_native_eval_golden`, the 13 rows that pinned the demotion change to `"BigReal"` with the python-flint prefix (16 significant digits, the exponent left to the sign check): `atan-of-power-past-i64` `1.570796326794896`; `asin-of-tiny-power` `8.225263339969959`; `acos-of-tiny-power` `1.570796326794896`; `sinh-of-tiny-quotient` `1e-19`; `cosh-of-tiny-quotient` `1`; `tanh-of-power-past-i64` `1`; `asinh-of-sum-past-i64` `44.36141955583649`; `acosh-of-power-past-i64` `44.44226394744681`; `atanh-of-tiny-quotient` `1.084202172468404`; `cbrt-of-power-past-i64` `4782969`; `atan-of-wide-intdiv` `1.570796326794896`; `atan-of-bigreal-literal` `1.570796326794896`; `atan-of-bigreal-zero` `0`.
  - `test_raises_math_error`: `atan-of-bigreal-past-double`, `cbrt-of-bigreal-past-double`, `asin-of-bigreal-subnormal-in-double`, `asin-of-bigreal-zero-in-double` leave it and become golden rows with the spec's values.
  - New golden rows, the spec's real cases: `atan(10^{400})`, `atan(1/10^{400})`, `asin(1/10^{400})`, `sinh(1/10^{400})`, `cosh(1/10^{400})`, `tanh(10^{400})`, `asinh(10^{400})`, `acosh(10^{400})`, `atanh(1/10^{400})`, `cbrt(10^{400})`, `cbrt(10^{60})`, `asinh(3^{40})`; the overflow rows `sinh(1000)`, `cosh(1000)` (`9.850355570085234`); `∠(3^{40})` as `"BigComplex"` pinned by `-0.7939515456131013`; the edge rows `asin(1-10^{-30})` `1.570796326794895` and `acosh(1+10^{-30})` `1.414213562373095`.

- [ ] **Step 2: Run to see it fail.** Run: `make native-test 2>&1 | grep -E "error:|FAILED|PASSED IN"`. Expected: build error, no BigReal overload. Then `PYTHONPATH=src .venv/bin/python -m pytest tests/py/e2e/test_eval_e2e.py -q -k "golden" 2>&1 | tail -3`. Expected: the new and changed rows fail (float, inf or an error today).

- [ ] **Step 3: Implement**: Boost.Multiprecision's `atan`, `asin`, `acos`, `sinh`, `cosh`, `tanh`; Boost.Math's `asinh`, `acosh`, `atanh`, `cbrt`; the inverse trig through the BigReal `from_radians`; `polar` from the BigReal `cos` and `sin` of `to_radians(a, unit)`, into a BigComplex through its component type. Delete the `Cbrt` `static_assert`.

- [ ] **Step 4: Run to see it pass.** Run: `make native-test 2>&1 | grep -E "FAILED|PASSED IN"`, then `PYTHONPATH=src .venv/bin/python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: all pass. A BigReal outside the domain (`asin(10^{400})`) has no BigComplex kernel until Task 2; no row of this task reaches it. A row whose `str` differs from the flint prefix, or any other red row, is reported, not edited.

- [ ] **Step 5: Commit** (after approval): `feat/calc: BigReal arms for inverse trig, hyperbolic, cube root and polar`.

### Task 2: BigComplex kernels, the cut, and speed

**Files:**
- Modify: `src/native/lib/calc/pub/calculator.hpp`, `src/native/lib/calc/trig.cpp`
- Test: `src/native/tests/unit/test_trig.cpp`, `src/native/tests/unit/test_eval.cpp`, `tests/py/e2e/test_eval_e2e.py`
- Docs: `docs/superpowers/findings/bigreal-domain.md`

**Interfaces:**
- Consumes: Task 1's BigReal `acos`, `acosh`, `atanh` (the cut reads them).
- Produces: `BigComplex asin(const BigComplex &a, AngleUnit unit) const`, same for `acos`, `atan`; `BigComplex sinh(const BigComplex &a) const`, same for `cosh`, `tanh`, `asinh`, `acosh`, `atanh`; `BigComplex polar(const BigComplex &a, AngleUnit unit) const`.

- [ ] **Step 1: Write the failing tests.**
  - `test_trig.cpp`, two typed tables (unit and unitless signature), the scaled `approx_big` at `1e-45` per part. Input `BigComplex("2", "1")`, RAD, python-flint at 50 digits:
    - `asin` `1.0634400235777520561894919970895510028518424086279` `1.4693517443681852732558443173616476167878033573348`
    - `acos` `0.50735630321714456304182969455020043924674229105965` `-1.4693517443681852732558443173616476167878033573348`
    - `atan` `1.1780972450961724644234912687298135815739385247657` `0.17328679513998632735430803036454414201887503359006`
    - `sinh` `1.9596010414216058970703520499893582784363201601846` `3.1657785132161681467407346171919055383791107678915`
    - `cosh` `2.0327230070196655294363434484995142637319904066388` `3.0518977991518000575121156868951054528884376177333`
    - `tanh` `1.0147936161466335681170541754179676141632174711235` `0.033812826079896690284370559725287301640187669330756`
    - `asinh` `1.5285709194809981612724561847936733932886832962359` `0.42707858639247612548064688331895685930333615088099`
    - `acosh` `1.4693517443681852732558443173616476167878033573348` `0.50735630321714456304182969455020043924674229105965`
    - `atanh` `0.40235947810852509365018983330654690988140033856713` `1.3389725222944935611241935759091442410843161725445`
  - The cut, rows of the same two tables, input `BigComplex("x", "0")`, upper side:
    - `asin` `2` RAD: `1.5707963267948966192313216916397514420985846996876` `1.3169578969248167086250463473079684440269819714675`; `asin` `-2` RAD: `-1.5707963267948966192313216916397514420985846996876` `1.3169578969248167086250463473079684440269819714675`; `asin` `1e400` DEG: `90` `52811.077527346274629652056955007576296084385343328`
    - `acos` `2` RAD: `0` `-1.3169578969248167086250463473079684440269819714675`; `acos` `-2` RAD: `3.1415926535897932384626433832795028841971693993751` `-1.3169578969248167086250463473079684440269819714675`
    - `acosh` `0.5`: `0` `1.0471975511965977461542144610931676280657231331250`; `acosh` `-2`: `1.3169578969248167086250463473079684440269819714675` `3.1415926535897932384626433832795028841971693993751`
    - `atanh` `2`: `0.54930614433405484569762261846126285232374527891137` `1.5707963267948966192313216916397514420985846996876`; `atanh` `-2`: `-0.54930614433405484569762261846126285232374527891137` `1.5707963267948966192313216916397514420985846996876`; `atanh` `1e400`: `1e-400` `1.5707963267948966192313216916397514420985846996876`, the real part compared within `1e-48` of itself, not of the modulus
  - One single case, its own signature: `polar(BigComplex("2", "1"), U::RAD)` is `-0.15309186567422629125834611841376286831184622646934` `0.33451182923926224842205082598376135540570473757314`.
  - `test_eval.cpp`: `sinh(1000+i) keeps its Complex` becomes `sinh(1000+i) overflows into BigComplex`, `Arm::BigCx`; the comment above it, about an op with no BigCx arm, goes with it unless another row still has none.
  - Golden rows, `"BigComplex"`, pinned by the imaginary part with its sign (the side of the cut): `asin(10^{400})` `+921.7271843781782`, `acos(10^{400})` `-921.7271843781782`, `acosh(-10^{400})` `+3.141592653589793`, `atanh(10^{400})` `+1.570796326794896`, `asin(10^{400}+0i)` `+921.7271843781782`, `sinh(1000+i)` `+8.288788402267571`.

- [ ] **Step 2: Run to see it fail.** Run: `make native-test 2>&1 | grep -E "error:|FAILED|PASSED IN"`. Expected: build error, no BigComplex overload. Then the golden run of Task 1 Step 2. Expected: the six new rows fail.

- [ ] **Step 3: Implement** each kernel as Boost's function of the same name on `cpp_complex_50`, `asin`, `acos`, `atan` through the BigComplex `from_radians`, `polar` as `exp(i·to_radians(a, unit))`. On the cut (in `asin`, `acos`, `acosh`, `atanh`: a zero imaginary part with the real part outside the real domain) each part comes from Task 1's BigReal functions by the spec's identities, then `from_radians` for the trig ones.

- [ ] **Step 4: Run to see it pass.** Run: `make native-test 2>&1 | grep -E "FAILED|PASSED IN"`, then `PYTHONPATH=src .venv/bin/python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: all pass; another red row is reported, not edited.

- [ ] **Step 5: Measure speed.** `scripts/native_probe eval EXPR --time 20` on master 7c4d714 (a detached worktree) and on the branch, for `asinh(3^{40})`, `atan(3^{40})`, `cbrt(3^{42})`, `asin(10^{400})`. Record the table in `docs/superpowers/findings/bigreal-domain.md`.

- [ ] **Step 6: Commit** (after approval): `feat/calc: BigComplex arms for inverse trig, hyperbolic and polar`.

### Task 3: BigComplex inverse functions and tanh off the cut (Kahan)

Added after the whole-branch review: Boost's BigComplex `asin`, `acos`, `asinh`, `acosh`, `atan`, `atanh`, `tanh` lose every digit for a large or negative real part (findings, "Boost's BigComplex inverse functions off the cut").

**Files:**
- Modify: `src/native/lib/calc/trig.cpp` (the BigComplex kernels Task 2 wrote; the Kahan helpers in its anonymous namespace, beside `big_complex`)
- Test: `src/native/tests/unit/test_trig.cpp` (Task 2's `big_cx_unit_cases` and `big_cx_cases`), `tests/py/e2e/test_eval_e2e.py` (`test_native_eval_golden`)

**Interfaces:**
- Consumes: Task 2's BigComplex kernels and their cut branches, Task 1's BigReal `acosh`, `asin`, `acos`.
- Produces: no new signature; the BigComplex `asin`, `acos`, `asinh`, `acosh`, `atan`, `atanh`, `tanh` change their bodies.

- [ ] **Step 1: Write the failing tests.** Rows of Task 2's two tables, python-flint at 50 digits (12000 bits):
  - `asin` `1e20`,`1` RAD: `1.5707963267948966192213216916397514420985846996876` `46.744849040440858989777061215145460720097554906936`
  - `asin` `1e30`,`1` RAD: `1.5707963267948966192313216916387514420985846996876` `69.770699970381315829956975761989102796108544793223`
  - `acos` `1e20`,`1` RAD: `1.0000000000000000000000000000000000000000166666667e-20` `-46.744849040440858989777061215145460720097554906936`
  - `atan` `0`,`1e400` RAD: `1.5707963267948966192313216916397514420985846996876` `1e-400`
  - `asinh` `-1e400`,`1`: `-921.72718437817821891661381399520385960851609558587` `1e-400`
  - `asinh` `0`,`-2` (the imaginary-axis cut): `1.3169578969248167086250463473079684440269819714675` `-1.5707963267948966192313216916397514420985846996876`
  - `acosh` `0`,`1e-400`: `1e-400` `1.5707963267948966192313216916397514420985846996876`
  - `atanh` `1e400`,`1`: `1e-400` `1.5707963267948966192313216916397514420985846996876`
  - `tanh` `1e20`,`1`: `1` `0` (the true imaginary part, about `1e-8.7e19`, is below BigComplex's range); `tanh` `2`,`1e5`: `0.96411463008011100529042529250500139490806333694749` `-0.0025242955859386733809329045770464437782261061486681`
  - Rename the golden id `asin-of-bigreal-zero-in-double` to `asin-of-bigreal-below-double`: it pins a value now, not a zero (review minor).
  - Golden rows, `"BigComplex"`: `asin(10^{20}+i)` `+46.744849040440`, `asin(10^{30}+i)` `+69.770699970381`, `asinh(-10^{400}+i)` `-921.72718437817`, `tanh(10^{20}+i)` `1`.

- [ ] **Step 2: Run to see it fail.** Run: `make native-test 2>&1 | grep -E "FAILED|PASSED IN"` and `PYTHONPATH=src .venv/bin/python -m pytest tests/py/e2e/test_eval_e2e.py -q -k golden 2>&1 | tail -3`. Expected: the new rows fail (wrong digits, `nan`, `-inf`, or the `asinh` cut on the other side).

- [ ] **Step 3: Implement.** Task 2's cut branches stay for a zero imaginary part outside the real domain; every other input, a zero imaginary part inside the domain included, takes:
  - `asin(z) = atan2(x, Re(ξη)) + i·asinh(Im(conj(ξ)η))`, `acos(z) = 2·atan2(Re ξ, Re η) + i·asinh(Im(conj(η)ξ))`, with `ξ = sqrt(1-x - iy)`, `η = sqrt(1+x + iy)`, then `from_radians`
  - `acosh(z) = asinh(Re(conj(ξ)η)) + 2i·atan2(Im ξ, Re η)`, with `ξ = sqrt(z-1)`, `η = sqrt(z+1)`
  - `atanh(z) = sgn(x)·log1p(4|x|/((1-|x|)^2+y^2))/4 + i·atan2(2y, (1-x)(1+x)-y^2)/2`, `log1p` under the `overflow_error<ignore_error>` policy (the poles `atan(±i)`)
  - `asinh(z) = -i·asin(iz)` in radians; a zero real part with $|y| > 1$ takes `acosh|y| + i·sgn(y)·π/2`, π/2 read from the BigReal `asin(1)`
  - `atan(z) = -i·atanh(iz)`, then `from_radians`
  - `tanh`: `t = tan(y)`, `s = sinh(x)`, `b = (1+t^2)s`, `d = 1+bs`; an infinite `d` gives `sgn(s)` and a zero imaginary part, otherwise `sqrt(1+s^2)·b/d + i·t/d`

  The real functions are Boost's on the BigComplex component type (`atan2`, `sqrt`, `tan`, `sinh` from Boost.Multiprecision; `asinh`, `log1p` from Boost.Math).

- [ ] **Step 4: Run to see it pass.** Run: `make native-test 2>&1 | grep -E "FAILED|PASSED IN"`, then `PYTHONPATH=src .venv/bin/python -m pytest tests/py/e2e --ignore=tests/py/e2e/ui -q`. Expected: all pass; Task 2's `2+i` and cut rows unchanged.

- [ ] **Step 5: Measure speed** of `asin(10^{20}+i)` and `atanh(10^{400}+i)` against Task 2's tip e0fcce5, recorded in the findings.

- [ ] **Step 6: Commit** (after approval), tests first: `test/calc: BigComplex inverse functions and tanh off the cut`, then `fix/calc: Kahan's formulas for the BigComplex inverse functions and tanh`.
