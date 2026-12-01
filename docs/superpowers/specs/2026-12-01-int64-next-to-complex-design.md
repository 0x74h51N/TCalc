# An integer past 2^53 next to a complex

Issue #240, milestone 22 (First release). Split from #239; the earlier measurements are in [imaginary-range.md](../findings/imaginary-range.md). Measured on 2026-12-01 with `scripts/probe eval`, `layers --ref`, `scripts/native_probe promote` and `literal` (`--unit rad`) on chore/probe-grade-bigcomplex ab8550e, the tree master 9c56523 merged.

## The bug

Complex is two doubles. An integer past $2^{53}$ next to a complex is turned into one, and a double does not hold every integer past $2^{53}$: `9007199254740993` ($2^{53}+1$) becomes `9007199254740992`. Two places do it:

- `coerce` (`eval/eval.cpp`): with a Complex operand present, every operand goes through `lift_to_complex`, which is `to_complex` (`value.hpp`), a `static_cast<double>` per part. `native_probe promote + int:9007199254740993 cx:0x0.0p+0,0x1.0000000000000p+0`: `coerce` gives `(9007199254740992+0j) 1j`.
- The imaginary literal (`literal_value`, `eval/literal.cpp`): the part before `i` is read by `parse_real`, and an Int64 there goes through `to_double` into `Complex(0, magnitude)`. `native_probe literal 9007199254740993i`: `complex 9007199254740992j`. A BigReal there already gives a BigComplex (`99999999999999999999i`).

The integer reaches `coerce` as an Int64 (`9007199254740993`) or as a Rational with denominator 1, the form an exact op leaves (`2^{53}+1`, `-9007199254740993`, `(9007199254740993/1)`, all `rat:…/1` on the `apply` row of `layers`). `--ref` grades the results as `0 ulp`: each is the closest double to the exact value, so the loss is the arm, not the arithmetic.

`coerce` already joins a BigReal and a Complex into BigComplex (`BigComplex > Complex > BigReal > Rational`), which holds the integer whole: `-9223372036854775808+i` (the literal is a BigReal) is a BigComplex today.

The issue's Expected column is the result line: `9007199254740993+i` and `i`. A BigComplex reaches the result line through `decimal_text(const BigComplex &, int)` (`value.hpp`, called by `format_result`), which writes the imaginary part's text and then `i`, so an imaginary part of one is `1i` and of minus one `-1i`, where a Complex shows `i` and `-i`: `i*10^{20}-10^{20}*i+i` shows `1i`, `10^{20}-i` shows `1e+20-1i`, `1+i` shows `1+i`. With the lift alone, `9007199254740993+i` would show `9,007,199,254,740,993+1i` and `9007199254740993i-9007199254740992i` would show `1i`, not the issue's Expected. #255 (PR #284) fixed the zero part in the same function; the unit part is its sibling and is fixed here.

## Decisions (human agent, 2026-12-01)

- An integer past $2^{53}$ next to a complex lifts to BigComplex.
- The real arm does not follow: an integer past $2^{53}$ next to a double stays the double (`9007199254740993*1e0` is `float 9007199254740992.0`). A double operand is one the user wrote as a double; `i` has no exact spelling, which is why the complex side differs.
- A fraction next to a complex keeps the Complex arm: `9007199254740993/2+i` is `4503599627370496+i`, the closest double to `4503599627370496.5`, as `1/3+i` keeps 16 digits. Every digit of such a result is #275's multiprecision mode.
- A BigComplex whose imaginary part is one shows `i`, as a Complex does; it is fixed with #240.

## Approaches

- A. The integer's magnitude decides: past $2^{53}$ (`kExactIntLimit`, `types.hpp`) it lifts to BigComplex. Chosen; below.
- B. Lift only an integer the double does not hold (`static_cast<double>(v) != v`). Rejected: neighbours would take different arms, `9007199254740994+i` a Complex and `9007199254740993+i` a BigComplex, shown in two different forms.
- C. A third complex type of two int64. Rejected: a new arm for one case, with no kernels.
- D. Lift every integer next to a complex to BigComplex. Rejected: every complex expression with an integer in it would run in BigComplex, `2+i` included.

This waited for #229 (PR #295, merged): ten ops took a Complex and had no BigComplex arm (`asin`, `acos`, `atan`, `sinh`, `cosh`, `tanh`, `asinh`, `acosh`, `atanh`, `∠`), and the lift would have turned `asin(9007199254740993+i)` into `unsupported operand type for asin`. #229 gave them their BigComplex arms; the `asin` row below is the check.

## The design

- One predicate in `value.hpp`, beside `to_complex` and `is_num_or_big`, since `literal.cpp` reads it too; the nearest existing check is the inline integer bound in `Calculator::real_power` (`calc/arithmetic.cpp:271-272`): an operand is an Int64 or a Rational with denominator 1 whose value `v` has `v > kExactIntLimit || v < -kExactIntLimit`. The comparison is written that way, not on a magnitude: int64's minimum reaches both places (`-9223372036854775807-1+i` reaches `coerce` as `rat:-9223372036854775808/1`; `native_probe literal -9223372036854775808i` reads it as an Int64), and `std::abs` or a negation of it is undefined behaviour.
- `coerce`: the BigComplex branch takes a Complex operand next to such an integer, as it takes a Complex next to a BigReal today; the `has_arm(arms, Arm::BigCx)` check stays. Every op with a Complex arm has a BigComplex arm (`native_probe kernel OP … --arms` over the whole op table, 2026-12-01), so the lift adds no `unsupported operand` error.
- `literal_value`: an Int64 before the `i` that the predicate takes gives `BigComplex(0, value)`, as a BigReal does. An Int64 at or under the limit stays a Complex.
- `decimal_text(const BigComplex &, int)`: when the imaginary part's text is `1` it writes `i`, when it is `-1` it writes `-i`. The text decides, not the value, as `decimal_text(const BigReal &)` decides on its rounded text: an imaginary part of `1+10^{-30}` is written `1` at 20 digits, so it shows `i` (`10^{20}+i*(1+10^{-30})` shows `1e+20+1i` today). The written `i` reads back as the same value the written `1i` does.
- The native `__str__` (`bind_bigcomplex.cpp`) is the `BigComplex("…")` text and keeps writing both parts and `1i`.
- The two probe readers of that text read an imaginary part written as a bare sign or nothing (`i`, `-i`, `1e+20+i`) as `1` or `-1`: `big_complex_operand` in `src/native/tools/probe/frame.hpp` (the `bigcx:` operand) and `_finite_big_complex` in `scripts/probes/grade.py` (grading a BigComplex row). `docs/probe.md` says an operand is in the form `probe layers` prints, so a row pastes back; once `decimal_text` writes `1e+20+i`, `layers` prints `bigcx:1e+20+i`, and both readers fail on it today (the imaginary text is `+` or empty). `1i` keeps reading as before. `docs/probe.md` gets one line on the form.
- The result line's other readers take the new text as they take the old: `format_result(value)` is put back into the expression by solve-and-continue and memory recall (`controller.py`), and `i`, `-i`, `1e+20+i`, `-1e+20-i` evaluate to the same values as `1i`, `-1i`, `1e+20+1i`, `-1e+20-1i` (`probe eval`, 2026-12-01). A Complex result is already written `i` there.
- Nothing else changes arm: an integer at or under $2^{53}$, a fraction, a double, and an integer alone (`sqrt(-9007199254740993)` is `94906265.62425156j`, 0 ulp) keep their arms.

## Cases

Expected is the exact value, written as `decimal_text` writes it after this change at 75 digits: the integer arithmetic of $2^{53}+1$ (the two powers computed with Python's integers), and for `sin` and `asin` the BigComplex kernel's value (`native_probe apply asin bigcx:9007199254740993+1i`, RAD), cut here at 20 digits.

The imaginary literal:

Input | Expected | Now (ab8550e)
--- | --- | ---
9007199254740993i | BigComplex 9007199254740993i | complex 9007199254740992j
-9007199254740993i | BigComplex -9007199254740993i | complex -9007199254740992j
9223372036854775807i | BigComplex 9223372036854775807i | complex 9.223372036854776e+18j
10^{20}+9007199254740993i | BigComplex 1e+20+9007199254740993i | BigComplex 1e+20+9007199254740992i
9007199254740992i | complex 9007199254740992j | the same

The integer next to a complex, through `coerce`:

Input | Expected | Now (ab8550e)
--- | --- | ---
9007199254740993\*i | BigComplex 9007199254740993i | complex 9007199254740992j
i\*9007199254740993 | BigComplex 9007199254740993i | complex 9007199254740992j
i9007199254740993 | BigComplex 9007199254740993i | complex 9007199254740992j
9007199254740993+i | BigComplex 9007199254740993+i | complex (9007199254740992+1j)
-9007199254740993+i | BigComplex -9007199254740993+i | complex (-9007199254740992+1j)
2^{53}+1+i | BigComplex 9007199254740993+i | complex (9007199254740992+1j)
(9007199254740993/1)+i | BigComplex 9007199254740993+i | complex (9007199254740992+1j)
9223372036854775807+i | BigComplex 9223372036854775807+i | complex (9.223372036854776e+18+1j)
9007199254740993+0.5i | BigComplex 9007199254740993+0.5i | complex (9007199254740992+0.5j)
9007199254740993/i | BigComplex -9007199254740993i | complex -9007199254740992j
(9007199254740993+i)/i | BigComplex 1-9007199254740993i | complex (1-9007199254740992j)
9007199254740993\*i\*i | BigComplex -9007199254740993 | complex (-9007199254740992+0j)
(9007199254740993+i)-9007199254740993 | BigComplex i | complex 1j (both operands round to the same double, so the loss cancels)
9007199254740993i-9007199254740992i | BigComplex i | complex 0j
(9007199254740993+i)^{2} | BigComplex 81129638414606699710187514626048+18014398509481986i | complex (8.112963841460668e+31+1.8014398509481984e+16j)
(9007199254740993+i)\*(9007199254740993-i) | BigComplex 8.112963841460669971018751462605e+31 (the exact `81129638414606699710187514626050`; `decimal_text` writes trailing zeros as an exponent) | complex (8.112963841460668e+31+0j)
-9223372036854775807-1+i | BigComplex -9223372036854775808+i | complex (-9.223372036854776e+18+1j)
(-9223372036854775807-1)\*i | BigComplex -9223372036854775808i | complex (-0-9.223372036854776e+18j)
sin(9007199254740993+i) | BigComplex, its parts `-1.3940251993182688` and `0.5039150273269378` at a double | complex (-1.3099612166973411-0.6211076798970772j)
asin(9007199254740993+i) | BigComplex 1.5707963267948965082…+37.429947750237046819…i | complex (1.5707963267948966+37.42994775023705j)
9007199254740992+i | complex (9007199254740992+1j) | the same
-9223372036854775808+i | BigComplex -9223372036854775808+i | the same value, written `+1i`
(9007199254740993\*10^{20})/10^{20}+i | BigComplex 9007199254740993+i | the same value, written `+1i`

The real arm and the fraction, unchanged:

Input | Expected and now (ab8550e)
--- | ---
9007199254740993\*1e0 | float 9007199254740992.0
9007199254740993+1e0 | float 9007199254740992.0
9007199254740993+1/2 | Rational 18014398509481987/2
9007199254740993/2+i | complex (4503599627370496+1j)
sqrt(-9007199254740993) | complex 94906265.62425156j

The result line (`format_result`; display groups the digits, written is the text put back into the expression):

Input | Display | Written | Now, display and written (ab8550e)
--- | --- | --- | ---
9007199254740993+i | 9,007,199,254,740,993+i | 9007199254740993+i | 9.007199254740992e+15+i
9007199254740993i-9007199254740992i | i | i | 0
-9007199254740993i | -9,007,199,254,740,993i | -9007199254740993i | -9.007199254740992e+15i
i\*10^{20}-10^{20}\*i+i | i | i | 1i
i\*10^{20}-10^{20}\*i-i | -i | -i | -1i
10^{20}+i | 1e+20+i | 1e+20+i | 1e+20+1i
10^{20}-i | 1e+20-i | 1e+20-i | 1e+20-1i
-10^{20}-i | -1e+20-i | -1e+20-i | -1e+20-1i
10^{20}+i\*(1+10^{-30}) | 1e+20+i | 1e+20+i | 1e+20+1i
10^{20}-i\*(1+10^{-30}) | 1e+20-i | 1e+20-i | 1e+20-1i
10^{20}+i\*(1-10^{-30}) | 1e+20+i | 1e+20+i | 1e+20+1i
10^{20}+2i | 1e+20+2i | 1e+20+2i | the same
10^{20}+i/2 | 1e+20+0.5i | 1e+20+0.5i | the same
1+i | 1+i | 1+i | the same (a Complex)
-i | -i | -i | the same (a Complex)

The written text reads back as the same value (the `round trip` row of `probe eval`): `i`, `-i`, `1e+20+i` today read back as the values `1i`, `-1i`, `1e+20+1i` do, and `9007199254740993+i` reads back as a BigComplex once the lift is in.

## Not in this spec

- A fraction next to a complex (above): #275.
- An integer past $2^{53}$ next to a double (above): it stays the double by decision.
- `polar` of an integer past $2^{53}$ and a real angle: both operands are real, no complex is next to the integer.
- A power of `i` past $2^{53}$: `i^{9007199254740993}` is `(0.851722824390676-0.5239925862185167j)` today, where the exact value is `i`. The lift makes it `1.47e-35+1i` (`native_probe apply ^ bigcx:0+1i int:9007199254740993`): far closer, still not exact. An exact power of `i` is its own change; the e2e row pins the new value with that reason.

## Tests

- The value rows, red first: the golden table of `tests/py/e2e/test_eval_e2e.py` checks the type name and `str`, and `str` writes 16 digits (`0-9.223372036854776e+18i`, `8.11296384146067e+31+…`), so it cannot see the last digit past $10^{16}$. Each changed row goes into the golden table for its type (red now: a Complex where a BigComplex is expected), and into a parametrized test beside `test_bigreal_exact_held_digits` that reads a BigComplex at 75 digits, `decimal_text(out, 75)` against the Expected text. That test is new: `test_bigreal_exact_held_digits` asserts a BigReal and compares a `Decimal`, which a complex text is not.
- The unchanged rows join the golden table as guards (green before and after), so a lift that reaches too far (the real arm, a fraction, $2^{53}$ itself) goes red.
- The result-line rows, red first, in the `FormatCase` table of `tests/py/e2e/ui/test_format_result_e2e.py`, beside `bigcomplex-imaginary-alone`: one row per form of the change (imaginary one alone, minus one alone, with a real part, with a minus sign, rounded from above and from below); the written form calls the same `decimal_text` and is covered by `test_default_output_reads_back`.
- `decimal_text` in the `bigcomplex_text_cases` table of `src/native/tests/unit/test_eval.cpp`: imaginary `1` alone (`i`), `-1` alone (`-i`), a real part with `1` and with `-1` (`1234+i`, `1234-i`), an imaginary part that writes as `1` (`1+10^{-30}`, `i`), and `2` (`2i`) as a guard.
- The probe readers: `GradeCase` rows in `tests/py/e2e/test_probes_e2e.py`, red first, one for each imaginary text the reader takes (`1e+20+i`, `1e+20-i`, `i`, `-i`); the first grades a BigComplex row written `1e+20+i` to `residual 0 rel 0, 0`, what the same row written `1e+20+1i` grades to today (`InvalidOperation` today); the `bigcx:` reader is run by hand (`native_probe apply + bigcx:1e+20+i int:1`, a `ProbeError` today) and shown in the PR, as the probe tools get no test pile of their own.
- `coerce` in `src/native/tests/unit/test_eval.cpp`: an Int64 past $2^{53}$ and a Complex, a Rational with denominator 1 past $2^{53}$ and a Complex, int64's minimum as a Rational with denominator 1 and a Complex, $2^{53}$ itself and a Complex (stays Complex), a fraction and a Complex (stays Complex), an Int64 past $2^{53}$ and a double (stays double).
- The literal in the `literal_cases` table: `9007199254740993i`, `9223372036854775807i`, `-9223372036854775808i` (int64's minimum, signed as `-2i` is there) and `9007199254740992i`.
- The rows of `imaginary-range.md` that name this loss are updated to the new result when the fix lands.
