# An integer past 2^53 next to a complex Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An integer past $2^{53}$ next to a complex keeps every digit, as a BigComplex, and a BigComplex whose imaginary part is one shows `i`, so the result line gives #240's Expected column.

**Architecture:** One predicate in `value.hpp` names an integer a double may not hold; `coerce` sends it with a Complex into the BigComplex branch the BigReal already takes, and `literal_value` makes the imaginary literal a BigComplex. `decimal_text(const BigComplex &)` writes `i` and `-i` for a unit imaginary part, and the two probe readers of that text read it back.

**Tech Stack:** C++20, Boost.Multiprecision, pybind11, pytest, python-flint (probe grading).

**Spec:** `docs/superpowers/specs/2026-12-01-int64-next-to-complex-design.md`

## Global Constraints

- Branch `fix/int64-next-to-complex`, from master 9c56523 (PR #296 merged). The line numbers below are from it.
- The bound is `kExactIntLimit` (`types.hpp:21`, $2^{53}$), compared as `v > kExactIntLimit || v < -kExactIntLimit`, never through `std::abs` or a negation (int64's minimum).
- The real arm next to a double and a fraction next to a complex do not change arm.
- The native `__str__` of a BigComplex (`bind_bigcomplex.cpp`) does not change.
- No magic numbers in native code; named casts only; no em dash anywhere.
- `make native-build` after every C++ change. Never run clang-tidy; the pre-push hook runs it.
- Run only the tests of what changed: `make native-test`, `PYTHONPATH=src python -m pytest <file>`. Never one pytest process over `tests/py`.
- Every commit waits for the human agent's approval of its diff. Run `make cpp-format` and `make py-lint-fix` before each. Commit messages are one line plus short `- ` bullets, no session link.

## Review Focus

- An op with a Complex arm that now gets a BigComplex: the spec measured every op has the arm; `asin`, `sin` and `^` rows in Task 2 exercise three kinds (inverse trig from #229, trig, a power with an integer exponent).
- $2^{53}$ itself and $-2^{53}$ stay Complex: rows in Task 2 (native `coerce` and literal, e2e golden).
- int64's minimum, through `coerce` as a Rational and through the literal as an Int64: rows in Task 2.
- The result line text is read back into the expression (solve-and-continue, memory recall): `test_default_output_reads_back` rows in Task 1 and Task 2.
- A probe row pastes back: the `bigcx:` reader is run by hand on `1e+20+i`, `i` and `-i` in Task 1.

## Task 1: A unit imaginary part writes `i`, and the probes read it back

**Files:**
- Modify: `src/native/lib/value.hpp:225-237` (`decimal_text(const BigComplex &, int)`)
- Modify: `src/native/tools/probe/frame.hpp:176-190` (`big_complex_operand`)
- Modify: `scripts/probes/grade.py:105-113` (`_finite_big_complex`)
- Modify: `docs/probe.md:116`
- Test: `src/native/tests/unit/test_eval.cpp:299-314` (`bigcomplex_text_cases`), `tests/py/e2e/ui/test_format_result_e2e.py:139` (`FORMAT_CASES`) and `:190-198` (`test_default_output_reads_back`), `tests/py/e2e/test_probes_e2e.py:325-343` (`GRADE_CASES`)

**Interfaces:**
- Produces: `decimal_text(const BigComplex &, int)` writes the imaginary part `1` as `i` and `-1` as `-i`, decided on the part's rounded text. Task 2's result-line rows rely on it.

- [ ] **Step 1: Write the failing native rows** in `bigcomplex_text_cases` (`Part` is `tcalc::detail::BigComplexComponent`, `kTextDigits` is 20):

```cpp
{.id = "imaginary one alone", .input = BigComplex(Part(0), Part(1)), .expected = "i"},
{.id = "imaginary minus one alone", .input = BigComplex(Part(0), Part(-1)), .expected = "-i"},
{.id = "both parts, imaginary one", .input = BigComplex(Part(1234), Part(1)), .expected = "1234+i"},
{.id = "both parts, imaginary minus one", .input = BigComplex(Part(1234), Part(-1)), .expected = "1234-i"},
{.id = "an imaginary part that writes as one",
 .input = BigComplex(Part(0), Part("1.000000000000000000000000000001")),
 .expected = "i"},
```

- [ ] **Step 2: Write the failing Python rows.**

In `FORMAT_CASES`, after `bigcomplex-both`, `FormatCase(_eval(EXPR), GROUP, EXPECTED)` with these ids:

Expr | group | Expected | id
--- | --- | --- | ---
`i*10^{20}-10^{20}*i+i` | True | `i` | bigcomplex-unit-imaginary
`i*10^{20}-10^{20}*i-i` | True | `-i` | bigcomplex-minus-unit-imaginary
`10^{20}+i` | True | `1e+20+i` | bigcomplex-real-and-unit
`10^{20}-i` | True | `1e+20-i` | bigcomplex-real-minus-unit
`10^{20}+i*(1+10^{-30})` | True | `1e+20+i` | bigcomplex-unit-above-rounds
`10^{20}+i*(1-10^{-30})` | True | `1e+20+i` | bigcomplex-unit-below-rounds

In `test_default_output_reads_back`: `pytest.param("10^{20}+i", id="bigcomplex-unit-imaginary")`, `pytest.param("i*10^{20}-10^{20}*i-i", id="bigcomplex-minus-unit-imaginary")`.

In `GRADE_CASES`: `GradeCase(Row("10^{20}+i", Layer.EVAL, "BigComplex", "1e+20+i", IN_RAD), "residual 0 rel 0, 0", "BigComplex with a unit imaginary part")`, and the same shape for `10^{20}-i` (`1e+20-i`, `residual 0 rel 0, 0`), `i*10^{20}-10^{20}*i+i` (`i`, `residual 0 rel 0`) and `i*10^{20}-10^{20}*i-i` (`-i`, `residual 0 rel 0`): one row for each imaginary text the reader takes (`+`, `-`, empty). The same row written `1e+20+1i` grades `residual 0 rel 0, 0` today (measured 2026-12-01); written `1e+20+i` it raises `InvalidOperation`.

- [ ] **Step 3: Run them red**

Run: `make native-build && make native-test 2>&1 | grep -E 'FAIL|passed|failed' | head -20`
Expected: the five new `decimal_text :: BigComplex` rows fail (`1i`, `-1i`, `1234+1i`, `1234-1i`, `1i`).

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/ui/test_format_result_e2e.py tests/py/e2e/test_probes_e2e.py -q 2>&1 | tail -15`
Expected: the six new `FORMAT_CASES` rows fail on `1i`; both read-back rows pass; the four `GradeCase` rows fail with `InvalidOperation`.

- [ ] **Step 4: Implement**

- `decimal_text(const BigComplex &, int)`: write the imaginary part's text as today; when that text is `1` drop it, when it is `-1` keep only the sign; then `i`. The `+` between the parts stays decided by `im > 0` as today.
- `big_complex_operand` (`frame.hpp`): the imaginary text between the split and the `i` is empty or `+` for `1`, `-` for `-1`; anything else reads through `read_big` as today.
- `_finite_big_complex` (`grade.py`): the same reading of an empty, `+` or `-` imaginary text.
- `docs/probe.md:116`: after `bigcx:RE+IMi`, add that an imaginary part of one is written `i` (`bigcx:1e+20+i`, `bigcx:-i`), as `decimal_text` writes it; `kOperandForms` in `src/native/tools/probe/main.cpp` gets `bigcx:1e+20+i` beside `bigcx:RE+IMi`.

- [ ] **Step 5: Run them green, and the probe by hand**

Run: `make native-build && make native-test 2>&1 | tail -3`
Expected: all pass.

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/ui/test_format_result_e2e.py tests/py/e2e/test_probes_e2e.py -q 2>&1 | tail -3`
Expected: all pass.

Run: `scripts/native_probe apply + bigcx:1e+20+i int:1; scripts/native_probe apply + bigcx:i int:1; scripts/native_probe apply + bigcx:-i int:1; scripts/probe eval --unit rad --ref -- '10^{20}+i' '-10^{20}-i'`
Expected: `BigComplex 100000000000000000001+i`, `BigComplex 1+i`, `BigComplex 1-i`; the two `eval` rows graded `residual 0 rel 0, 0`. Paste the output into the ledger for the PR.

- [ ] **Step 6: Commit** (after the human agent approves the diff)

```bash
git add src/native/lib/value.hpp src/native/tools/probe/frame.hpp scripts/probes/grade.py docs/probe.md src/native/tests/unit/test_eval.cpp tests/py/e2e/ui/test_format_result_e2e.py tests/py/e2e/test_probes_e2e.py
git commit -m "fix/native: a BigComplex with an imaginary part of one writes i"
```

## Task 2: An integer past 2^53 next to a complex lifts to BigComplex

**Files:**
- Modify: `src/native/lib/value.hpp`, beside `to_complex` (`:149-160`): the predicate
- Modify: `src/native/lib/eval/eval.cpp:315-325` (`coerce`, the BigComplex branch)
- Modify: `src/native/lib/eval/literal.cpp:200-207` (`literal_value`, the Int64 magnitude)
- Test: `src/native/tests/unit/test_eval.cpp` (a new table after `coerce :: permute`, `:396`; `literal_cases` `:884-902`; `literal_arm_cases` `:913-922`), `tests/py/e2e/test_eval_e2e.py` (golden table; a new test after `test_bigreal_exact_held_digits`, `:1141`), `tests/py/e2e/ui/test_format_result_e2e.py`

**Interfaces:**
- Consumes: Task 1's `decimal_text` (`i` for a unit imaginary part).
- Produces: `inline bool past_exact_int(const Value &v)` in `value.hpp`: true for an Int64, or a Rational with denominator 1, whose value is past `kExactIntLimit` either way; false for anything else.

- [ ] **Step 1: Write the failing e2e rows.**

Golden table (`test_native_eval_golden`), under a `# An integer past 2^53 next to a complex (#240)` heading row comment; a BigComplex row is checked by type, by the part given being in `str(out)`, and by `str(out)` starting with `-` exactly when the part does. `str` writes 16 digits and both parts; the values are its text, measured 2026-12-01 on the same expressions through a BigReal (`((9007199254740993*10^{20})/10^{20})/i` is `0-9007199254740993i`, `-99999999999999999999i` is `0-1e+20i`, `-9223372036854775808*i` is `-0-9.223372036854776e+18i`). If a row's text differs after Step 4 only in its zero part's sign, report it; do not edit the row to pass.

Expr | type | value | id
--- | --- | --- | ---
`9007199254740993i` | BigComplex | `9007199254740993i` | int-past-2-53-imaginary-literal
`-9007199254740993i` | BigComplex | `0-9007199254740993i` | int-past-2-53-negative-imaginary-literal
`9223372036854775807i` | BigComplex | `0+9.223372036854776e+18i` | int64-max-imaginary-literal
`10^{20}+9007199254740993i` | BigComplex | `+9007199254740993i` | bigreal-plus-int-past-2-53-imaginary
`9007199254740993*i` | BigComplex | `9007199254740993i` | int-past-2-53-times-i
`i*9007199254740993` | BigComplex | `9007199254740993i` | i-times-int-past-2-53
`i9007199254740993` | BigComplex | `9007199254740993i` | i-prefix-int-past-2-53
`9007199254740993+i` | BigComplex | `9007199254740993+1i` | int-past-2-53-plus-i
`-9007199254740993+i` | BigComplex | `-9007199254740993+1i` | negative-int-past-2-53-plus-i
`2^{53}+1+i` | BigComplex | `9007199254740993+1i` | power-past-2-53-plus-i
`(9007199254740993/1)+i` | BigComplex | `9007199254740993+1i` | rational-integer-past-2-53-plus-i
`9223372036854775807+i` | BigComplex | `9.223372036854776e+18+1i` | int64-max-plus-i
`9007199254740993+0.5i` | BigComplex | `9007199254740993+0.5i` | int-past-2-53-plus-half-i
`9007199254740993/i` | BigComplex | `0-9007199254740993i` | int-past-2-53-over-i
`(9007199254740993+i)/i` | BigComplex | `1-9007199254740993i` | int-past-2-53-plus-i-over-i
`9007199254740993*i*i` | BigComplex | `-9007199254740993+0i` | int-past-2-53-times-i-squared
`(9007199254740993+i)-9007199254740993` | BigComplex | `0+1i` | int-past-2-53-cancels
`9007199254740993i-9007199254740992i` | BigComplex | `0+1i` | int-past-2-53-imaginary-difference
`(9007199254740993+i)^{2}` | BigComplex | `8.11296384146067e+31+1.801439850948199e+16i` | int-past-2-53-plus-i-squared
`(9007199254740993+i)*(9007199254740993-i)` | BigComplex | `8.11296384146067e+31+0i` | int-past-2-53-conjugate-product
`-9223372036854775807-1+i` | BigComplex | `-9.223372036854776e+18+1i` | int64-min-plus-i
`(-9223372036854775807-1)*i` | BigComplex | `-0-9.223372036854776e+18i` | int64-min-times-i
`sin(9007199254740993+i)` | BigComplex | `-1.39402519931826` | sin-int-past-2-53-plus-i
`asin(9007199254740993+i)` | BigComplex | `1.57079632679489` | asin-int-past-2-53-plus-i
`9007199254740992+i` | complex | `(9007199254740992.0, 1.0)` | two-53-plus-i-stays-complex
`9007199254740992i` | complex | `(0.0, 9007199254740992.0)` | two-53-imaginary-stays-complex
`9007199254740993*1e0` | float | `9007199254740992.0` | int-past-2-53-times-double-stays-double
`9007199254740993+1e0` | float | `9007199254740992.0` | int-past-2-53-plus-double-stays-double
`9007199254740993+1/2` | Rational | `18014398509481987/2` | int-past-2-53-plus-half-stays-rational
`9007199254740993/2+i` | complex | `(4503599627370496.0, 1.0)` | fraction-past-2-53-plus-i-stays-complex
`sqrt(-9007199254740993)` | complex | `(0.0, 94906265.62425156)` | sqrt-negative-int-past-2-53-stays-complex
`i^{9007199254740993}` | BigComplex | measured in Step 5 | i-power-past-2-53

The `i^{9007199254740993}` row is a pin: write it after Step 4 with the measured `str(out)` part and a comment `# Pinned 2026-12-01: the lift brings it from (0.85-0.52j) to near i; an exact power of i is its own change.` The `sin` and `asin` values are the BigComplex kernel's (`native_probe apply asin bigcx:9007199254740993+1i`), their double parts graded against python-flint in the spec.

A new test after `test_bigreal_exact_held_digits`: `test_bigcomplex_exact_held_digits(expr: str, expected: str)`, asserting `isinstance(out, calc_native.BigComplex)` and `calc_native.decimal_text(out, 75) == expected`; one-line comment: `str` writes 16 digits, so the golden table cannot see the last digit of these. Rows (`expr`, `expected`, `id`): every changed row of the spec's two value tables except `sin` and `asin`, with the spec's Expected text, for example `param("9223372036854775807+i", "9223372036854775807+i", id="int64-max-plus-i")`, `param("(9007199254740993+i)^{2}", "81129638414606699710187514626048+18014398509481986i", id="int-past-2-53-plus-i-squared")`, `param("(9007199254740993+i)*(9007199254740993-i)", "8.112963841460669971018751462605e+31", id="int-past-2-53-conjugate-product")` (trailing zeros become the exponent; measured 2026-12-01 on the BigReal stand-in), `param("-9223372036854775807-1+i", "-9223372036854775808+i", id="int64-min-plus-i")`, `param("9007199254740993i-9007199254740992i", "i", id="int-past-2-53-imaginary-difference")`; and the two unchanged BigComplex rows (`-9223372036854775808+i`, `(9007199254740993*10^{20})/10^{20}+i`) as guards.

`FORMAT_CASES`: `9007199254740993+i` True `9,007,199,254,740,993+i` (`int-past-2-53-plus-i`), False `9007199254740993+i` (`int-past-2-53-plus-i-written`); `9007199254740993i-9007199254740992i` True `i` (`int-past-2-53-imaginary-difference`); `-9007199254740993i` True `-9,007,199,254,740,993i` (`int-past-2-53-negative-imaginary`), False `-9007199254740993i` (`int-past-2-53-negative-imaginary-written`).

`test_default_output_reads_back`: `pytest.param("9007199254740993+i", id="int-past-2-53-plus-i")`.

- [ ] **Step 2: Write the failing native rows.**

A table after `coerce :: permute`, every row `OpId::Add`, every output operand of `coerce(OpId::Add, tc.input)` checked against `tc.expected`:

```cpp
/// Case row for coerce where the arm every operand lands on is the claim.
using CoerceArmCase = Case<std::vector<Value>, Arm>;
```

It reuses the file's `Case<InputT, ExpectedT>` template (`test_eval.cpp:64-69`), beside `ArmCase` and `ApplyArmCase`; the table's comment: an integer past 2^53 next to a Complex keeps its digits in a BigComplex (#240).

Rows (`Complex(0.0, 1.0)` as the complex operand): Int64 `9007199254740993` → `Arm::BigCx` ("an Int64 past 2^53"); Int64 `-9007199254740993` → `BigCx`; `Rational(9007199254740993)` → `BigCx` ("a Rational integer past 2^53"); `Rational(std::numeric_limits<std::int64_t>::min())` → `BigCx` ("int64 min as a Rational"); Int64 `9007199254740992` → `Arm::Cx` ("2^53 itself"); Int64 `-9007199254740992` → `Cx`; `Rational(9007199254740993, 2)` → `Cx` ("a fraction"); and Int64 `9007199254740993` with `Value{1.0}` (no complex) → `Arm::Double` ("next to a double"). Loop with `test_detail::with_case(ctx, std::string("coerce :: ") + tc.id, ...)`.

`literal_cases`: `{.id = "imaginary 2^53", .input = "9007199254740992i", .expected = Value{Complex(0.0, 9007199254740992.0)}}`. `literal_arm_cases`: `"9007199254740993i"`, `"9223372036854775807i"`, `"-9223372036854775808i"` → `Arm::BigCx` (ids "an imaginary integer past 2^53", "an imaginary int64 max", "an imaginary int64 min").

- [ ] **Step 3: Run them red**

Run: `make native-test 2>&1 | grep -E 'FAIL' | head -20`
Expected: the four `BigCx` coerce rows and the three literal arm rows fail; the `Cx`, `Double` and `imaginary 2^53` rows pass.

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q -k "2-53 or two-53 or int64-m" 2>&1 | tail -15` and `PYTHONPATH=src python -m pytest tests/py/e2e/ui/test_format_result_e2e.py -q 2>&1 | tail -8`
Expected: every changed row fails (a `complex` where a `BigComplex` is expected, or the digits); every `stays` row and the two BigComplex guards pass.

- [ ] **Step 4: Implement**

- `past_exact_int(const Value &v)` in `value.hpp`, beside `to_complex`, with a one-line comment: an integer past $2^{53}$, which a double may not hold.
- `coerce`: the BigComplex branch's condition becomes `has_arm(present, Arm::BigCx) || (has_complex && (has_big || std::ranges::any_of(args, past_exact_int)))`; its comment names the integer beside the BigReal.
- `literal_value`: an Int64 the predicate takes returns `Value{BigComplex(0, detail::BigComplexComponent(to_big(*i)))}`, as the BigReal arm below it does; the comment above `parse_real` names it.

- [ ] **Step 5: Run them green and pin the power of i**

Run: `make native-build && make native-test 2>&1 | tail -3`
Expected: all pass.

Run: `scripts/probe eval --unit rad -- 'i^{9007199254740993}'`
Expected: a `BigComplex` near `i` (`1.47e-35+1i` in the spec). Write the golden row with a part of that `str(out)` and the pin comment from Step 1.

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q 2>&1 | tail -3` and `PYTHONPATH=src python -m pytest tests/py/e2e/ui/test_format_result_e2e.py -q 2>&1 | tail -3`
Expected: all pass.

Run: `scripts/probe eval --unit rad --ref -- '9007199254740993+i' 'sin(9007199254740993+i)' 'asin(9007199254740993+i)'`
Expected: `BigComplex` rows; the display row of the first is `9,007,199,254,740,993+i`; `sin` and `asin` graded by their relative error per part. Paste into the ledger for the PR.

- [ ] **Step 6: Commit** (each after the human agent approves its diff)

```bash
git add src/native/lib/value.hpp src/native/lib/eval/eval.cpp src/native/lib/eval/literal.cpp src/native/tests/unit/test_eval.cpp
git commit -m "fix/eval: an integer past 2^53 next to a complex lifts to BigComplex"
git add tests/py/e2e/test_eval_e2e.py tests/py/e2e/ui/test_format_result_e2e.py
git commit -m "test/eval: an integer past 2^53 next to a complex keeps its digits"
```

## Task 3: Docs

**Files:**
- Modify: `docs/superpowers/findings/imaginary-range.md:20,26,33` and its line in `docs/superpowers/findings/README.md:21`
- Add: the spec and this plan

- [ ] **Step 1: Update the finding.** Lines 20, 26 and 33 name `9007199254740993i`, `9007199254740993*i` and `9007199254740993+i` as `9007199254740992j` and call the lift "that narrowing, not a fault of its own". Add a dated entry (`### 2026-12-01: #240`) that they are BigComplex now and why (the decision in the spec), and change line 33's verdict to point to it; the earlier measurements stay as what master showed then. The README line adds `#240`.

- [ ] **Step 2: Commit** (after the human agent approves the diff)

```bash
git add docs/superpowers/specs/2026-12-01-int64-next-to-complex-design.md docs/superpowers/plans/2026-12-01-int64-next-to-complex.md docs/superpowers/findings/imaginary-range.md docs/superpowers/findings/README.md
git commit -m "docs/superpowers: int64 next to a complex spec, plan and finding"
```
