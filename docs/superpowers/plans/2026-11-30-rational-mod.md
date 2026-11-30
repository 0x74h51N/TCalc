# Rational mod Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `mod` of two exact operands (fractions, decimals, integers) gives the exact remainder, and a remainder past int64 retries in BigReal (#262).

**Architecture:** One truncated division of two Rationals, `calc_detail::trunc_div(Rational, Rational)`, beside the BigReal `trunc_div`; a Rational `mod` kernel reads its remainder and the Rational `intdiv` its quotient. The `Mod` row gets `retry_in_big`, as `IntDiv` has.

**Tech Stack:** C++20, Boost.Rational over `int256_t` (`WideRational`), pybind11, pytest.

**Spec:** `docs/superpowers/specs/2026-11-30-rational-mod-design.md`

## Global Constraints

- Branch `fix/rational-mod`, from master 2986617 (PR #292 merged); its `src` and `tests` are 4fc7f99's. The line numbers below are from it.
- The remainder has the sign of the dividend.
- No magic numbers in native code; int64 limits come from `std::numeric_limits`. Named casts only. No em dash anywhere.
- `make native-build` after every C++ change. Never run clang-tidy; the pre-push hook runs it.
- Every commit waits for the human agent's approval of its diff. Run `make cpp-format` and `make py-lint-fix` before each.

## Review Focus

- A divisor larger than the dividend: `mod(1/3,7/2)` is `1/3` (quotient zero). Row in Task 2.
- A double operand keeps the double arm: `mod(1e-3,1/3)` stays `float 0.001`. Row in Task 2.
- `intdiv` through the new helper keeps its results, its retry included: the existing rows `intdiv-past-i64-widens`, `intdiv(9223372036854775807,1)`, `intdiv(-9223372036854775807,2)` and the native `intdiv` rows stay green (Task 1 and Task 2 runs).
- The BigReal retry is right to the digits it shows: the remainder is a difference of near values (`1/3` minus `q/9223372036854775807`). Task 2 measures the held digits against the exact fraction and records them.
- A quotient past int64 with a remainder that fits: `mod(9223372036854775807,1/2)` is `0`, no retry. Row in Task 2.

### Task 1: Rational truncated division and the Rational mod kernel

**Files:**
- Modify: `src/native/lib/calc/internal/helpers.hpp:69-72` (`BigDivRem`), `:192-208` (BigReal `trunc_div`), after `:498-508` (`narrow`)
- Modify: `src/native/lib/calc/arithmetic.cpp:156-163` (Rational `intdiv`), beside it the new Rational `mod`
- Modify: `src/native/lib/calc/pub/calculator.hpp:93`
- Test: `src/native/tests/unit/test_rational.cpp` (add `<cstdint>`, `<limits>`, `<string>`, `<vector>` to its includes)

**Interfaces:**
- Produces: `template <class T> struct DivRem { T quot; T rem; };` replacing `BigDivRem`; `DivRem<BigReal> trunc_div(const BigReal &, const BigReal &)` (body unchanged); `DivRem<WideRational> trunc_div(const Rational &a, const Rational &b)`; `Rational Calculator::mod(const Rational &a, const Rational &b) const`.

- [ ] **Step 1: Write the failing tests** in `test_rational.cpp`, as one typed table looped with `test_detail::with_case(ctx, std::string("rational :: mod ") + tc.id, ...)`, the shape of `big_div_cases` in `test_arithmetic.cpp`:

```cpp
// The exact remainder, sign of the dividend; a double could not hold these (#262).
struct RationalModCase {
    const char *id;
    Rational x;
    Rational y;
    Rational expected;
};
const std::vector<RationalModCase> rational_mod_cases = {
    {.id = "fraction", .x = Rational(7, 2), .y = Rational(1, 3), .expected = Rational(1, 6)},
    {.id = "negative dividend", .x = Rational(-7, 2), .y = Rational(1, 3), .expected = Rational(-1, 6)},
    {.id = "negative divisor", .x = Rational(7, 2), .y = Rational(-1, 3), .expected = Rational(1, 6)},
    {.id = "negative both", .x = Rational(-7, 2), .y = Rational(-1, 3), .expected = Rational(-1, 6)},
    {.id = "integer past 2^53", .x = Rational(9007199254740993), .y = Rational(2), .expected = Rational(1)},
    {.id = "quotient past int64", .x = Rational(std::numeric_limits<std::int64_t>::max()), .y = Rational(1, 2), .expected = Rational(0)},
    {.id = "divisor over dividend", .x = Rational(1, 3), .y = Rational(7, 2), .expected = Rational(1, 3)},
};
```

Two single cases, `EXPECT_THROWS` rows: `"rational :: mod zero divisor throws"` (`c.mod(Rational(7, 2), Rational(0))`) and `"rational :: mod remainder past int64 throws"` (`c.mod(Rational(1, 4000000007), Rational(1, 4000000009))`).

- [ ] **Step 2: Run to see it fail**

Run: `make native-build && make native-test 2>&1 | tail -20`
Expected: build error, no `mod` overload takes two `Rational`s (`Rational` has no implicit conversion; its int64 constructor is `explicit`). That is the red.

- [ ] **Step 3: Implement**
  - `BigDivRem` becomes `DivRem<T>`; the BigReal `trunc_div` returns `DivRem<BigReal>`, its body unchanged.
  - The Rational `trunc_div` goes after `narrow`: `q = widen(a) / widen(b)`, quotient `WideRational(q.numerator() / q.denominator())` (int256 division truncates toward zero), remainder `widen(a) - widen(b) * quot`. No snap, no fix-up.
  - `Calculator::mod(const Rational &, const Rational &)`: `require_nonzero(b.frac)`, then `narrow` of the remainder, `math_error()` when it does not fit. Declared in `calculator.hpp` beside the Rational `intdiv`.
  - The Rational `intdiv` takes `trunc_div(a, b).quot` and keeps its `narrow` and `math_error`.

- [ ] **Step 4: Run to see it pass**

Run: `make native-build && make native-test 2>&1 | tail -5`
Expected: every native test passes, the new `rational :: mod` rows and the existing `intdiv` rows included.

- [ ] **Step 5: Commit** (after the human agent approves the diff)

```bash
git add src/native/lib/calc/internal/helpers.hpp src/native/lib/calc/arithmetic.cpp src/native/lib/calc/pub/calculator.hpp src/native/tests/unit/test_rational.cpp
git commit -m "fix/calc: mod of two exact operands keeps the exact remainder"
```

### Task 2: The Mod retry and the end to end rows

**Files:**
- Modify: `src/native/lib/parser/pub/ops.hpp:1160` (the `Mod` row)
- Test: `tests/py/e2e/test_eval_e2e.py` (golden table `test_native_eval_golden`; `test_bigreal_kept_off_the_integer`)

**Interfaces:**
- Consumes: `Rational Calculator::mod(const Rational &, const Rational &)` from Task 1, which throws past int64.

- [ ] **Step 1: Write the failing rows**
  - Golden table, a block headed `# mod of exact operands (#262)`, each `param(expr, "Rational", text, id=...)`: `mod(7/2,1/3)` `1/6` (mod-fraction), `mod(5/3,1/4)` `1/6` (mod-fraction-quarter), `mod(3.5,1/3)` `1/6` (mod-decimal-dividend), `mod(1/3,0.1)` `1/30` (mod-decimal-divisor), `mod(-7/2,1/3)` `-1/6` (mod-negative-dividend), `mod(7/2,-1/3)` `1/6` (mod-negative-divisor), `mod(-7/2,-1/3)` `-1/6` (mod-negative-both), `mod(3,1/2)` `0` (mod-exact-zero), `mod(0,1/3)` `0` (mod-zero-dividend), `mod(9223372036854775807,1/2)` `0` (mod-quotient-past-i64), `mod(10^{18}+1/3,7)` `4/3` (mod-fraction-past-2-53), `mod(9223372036854775807/2,1/3)` `1/6` (mod-large-fraction), `mod(9007199254740993,2)` `1` (mod-integer-past-2-53), `mod(1000000000000000001,7)` `2` (mod-integer-past-2-53-by-7), `mod(-7,3)` `-1` (mod-negative-integer), `mod(1/3,7/2)` `1/3` (mod-divisor-over-dividend).
  - Golden table, double arm: `param("mod(1e-3,1/3)", "float", 0.001, id="mod-double-operand-stays-float")`.
  - The three rows `mod-exact-division-stays-float`, `mod-exact-division-large-divisor`, `mod-remainder-stays-float` do not go red: the golden `float` branch accepts a Rational through `to_double`. They would silently stop reaching the double arm (`Trait::ExactZero`), so they change their input to a double operand and keep their id and expected: `mod(9.3e1,3)` `0.0`, `mod(9.3e1,31)` `0.0`, `mod(9.2e1,3)` `2.0`. Probe `mod(9.3e1,31)` first (`scripts/native_probe eval`); it must be `float 0.0`.
  - `test_bigreal_kept_off_the_integer`: `param("mod(1/3,1/9223372036854775807)", "3.6140072416183481138e-20", id="mod-remainder-past-i64-retries")`, `param("mod(1/4000000007,1/4000000009)", "1.2499999950000000151e-19", id="mod-remainder-past-i64-denominator")`.
  - `mod(7/2,0)` Math error and `intdiv(7/2,1/3)` `10` already have rows or are covered by Task 1; no new row.

- [ ] **Step 2: Run to see it fail**

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q -k "mod" 2>&1 | tail -15`
Expected: the Rational rows pass already (Task 1 built the kernel); the two retry rows FAIL with `expected BigReal, got float`: with no retry arm, `apply`'s catch (`eval/eval.cpp:467-500`) lowers the operands to double and runs the double kernel. The moved double rows and `mod-double-operand-stays-float` pass. If a Rational row fails, Task 1 is wrong: stop.

- [ ] **Step 3: Implement**: wrap the `Mod` row in `with_retry_arm(..., detail::retry_in_big)` as `IntDiv` is, keeping `Trait::ExactZero`.

- [ ] **Step 4: Run to see it pass**

Run: `make native-build && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q 2>&1 | tail -3`
Expected: all pass.

- [ ] **Step 5: Measure the retry against the exact value**

Run: `scripts/probe eval "mod(1/3,1/9223372036854775807)" "mod(1/4000000007,1/4000000009)" --ref`
Expected: the eval line is BigReal, and its error against the python-flint reference is within BigReal's 50 digits. Record the two error figures in `docs/superpowers/findings/combinatorics.md` under the mod entries, dated. If either is past 50 digits, stop and report: the spec's claim does not hold.

- [ ] **Step 6: Run the Python tests mod reaches**

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/test_reductions_e2e.py tests/py/e2e/test_probes_e2e.py -q 2>&1 | tail -3`
Expected: all pass (`test_fixed_arity_calls` compares a non-number by `str`, and `str` of Rational 1 is `1`; `mod(-7,2)` is an exact `fmpq(-1)` probe row). A failure that pins a float type is reported, not edited.

- [ ] **Step 7: Commit** (after the human agent approves the diff)

```bash
git add src/native/lib/parser/pub/ops.hpp tests/py/e2e/test_eval_e2e.py docs/superpowers/findings/combinatorics.md
git commit -m "fix/eval: mod retries in BigReal when the exact remainder is past int64"
```
