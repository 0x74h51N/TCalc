# ln and log of a fraction near 1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `ln` and `log` of an exact fraction (near 1, negative, or with a base near 1) give the nearest double instead of the cast's loss (#278).

**Architecture:** One function, `calc_detail::log_fraction`, gives $\ln|x|$ of a Rational in long double (`log1pl` in the band, `logl` outside). `ln` gets a Rational kernel returning `std::variant<double, Complex>`; `log` keeps its exact Rational kernel and gets an exact retry on its op row for every log that kernel refuses. Which path runs is decided on the integers, before any log.

**Tech Stack:** C++20 native core (`src/native/lib`), pytest e2e.

**Spec:** `docs/superpowers/specs/2026-12-01-log-near-one-design.md`. Its The design section is the code, its Tests section the rows. Findings: `docs/superpowers/findings/log-near-one.md`, `macos-regressions.md`.

## Global Constraints

- Every check names its input (The design section); no task adds a check that is not listed there.
- Every value is computed in long double and rounded to double once.
- `Rational` (`types.hpp:37`) has `==` and `!=` and no ordering: a sign is read from `numerator()` (the denominator is positive), `x == 0` as `x.numerator() == 0`, `b == 1` as `b == Rational(1)`. `|n|` is taken in long double (`-static_cast<long double>(n)`), never with `std::abs` on the int64.
- Tests: rows in existing tables only, no new test function and no new native table (the spec's Tests section). Every expected value is a literal.
- Use what exists: `double_holds(std::int64_t)` (`types.hpp:24`), `calc_detail::require`, `with_exact_retry` and the `exact_product` shape (`ops.hpp:1094`, `:1115`), the `to_value(const CollectionItem &)` overload as the shape of the new one.
- No `NOLINT`, no C-style cast, no bare numeric literal in native code; `-Wconversion` clean. The long double logs are the `<cmath>` overloads on a long double operand (`std::log1p`, `std::log`); the `l`-suffixed names in the spec are those calls.
- No commit without the human agent's approval: each commit step shows the diff and waits. Never run clang-tidy; run `make cpp-format` and `make py-lint-fix` before each commit.

## Baseline

- [ ] **Before Task 1:** on the current build, one run each: `scripts/native_probe apply ln int:3 --time 2000`, `scripts/native_probe apply ln int:-2 --time 2000`, `scripts/native_probe apply log int:-2 --time 2000`, `scripts/native_probe apply log int:2 --time 2000`. Task 1 Step 5 and Task 2 Step 5 compare against them.

## Review Focus

- `ln(1)`, `log 1000`, `log int:8 int:2`: `float 0.0`, `Rational 3`, `Rational 3`, unchanged (existing rows `:341`, `:660`, native `RatBinCase`).
- `ln(2)`, `ln(3)`, `ln(-2)`: the doubles of today (the cast branch); `ln(2)` is held at `:1649`.
- `ln(0)`, `log int:5 int:1`, `log int:4 int:-2`: the Math error of today; `log int:-8 int:-2`: the Complex of today (`:680`).
- `ln((-9223372036854775807-1))`: `43.66827237527655+3.141592653589793i`, the numerator never negated.
- A BigReal operand (`ln(10^{-400})`, `log(-1e400)`): the BigReal and BigComplex arms, untouched.

### Task 1: `log_fraction` and the Rational `ln` kernel

**Files:**
- Modify: `src/native/lib/types.hpp` (`double_holds(const Rational &)` after `struct Rational`; `<bit>`), `src/native/lib/calc/internal/helpers.hpp` (`log_fraction` in `calc_detail`), `src/native/lib/calc/pub/calculator.hpp`, `src/native/lib/calc/transcendental.cpp`, `src/native/lib/value.hpp`, `src/native/lib/parser/pub/ops.hpp` (`Trait::RationalFinal`, on the `Ln` row), `src/native/lib/eval/eval.cpp` (the catch, `:471`)
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Produces: `bool double_holds(const Rational &x)`; `long double calc_detail::log_fraction(const Rational &x)`, $\ln|x|$ for `x != 0`; `std::variant<double, Calculator::Complex> Calculator::ln(const Rational &a) const`; `Value to_value(const std::variant<double, Complex> &)`; `ops::Trait::RationalFinal`.

- [ ] **Step 1: Write the failing rows** in `ROOT_CASES` (`RootCase(expr, expected, ulps, id)`, `test_eval_e2e.py:1371`), ulps 0, the `ln` rows of the spec's Tests section:
  - `ln(999999999999999999/1000000000000000000)` `-1e-18`; `ln(1000000000000000001/1000000000000000000)` `1e-18`; `ln(9007199254740993/9007199254740992)` `1.1102230246251565e-16`; `ln(9223372036854775807/9223372036854775806)` `1.0842021724855044e-19`; `ln(-1000000000000000001/1000000000000000000)` `complex(1e-18, 3.141592653589793)`; `ln(7/3)` `0.8472978603872036`
  - `ln(4503599627370495/4503599627370496)` `-2.2204460492503136e-16`; `f"ln({I64_MIN})"` `complex(43.66827237527655, 3.141592653589793)`
- [ ] **Step 2:** `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -k root_correctly_rounded -q`. Expected: the first six rows red (`0.0`, or `0.8472978603872037` for `ln(7/3)`), the last two green.
- [ ] **Step 3: Implement** `double_holds(const Rational &)` (`std::has_single_bit` on the denominator as `std::uint64_t`, `double_holds(numerator)`), `log_fraction` (`diff` as `n - d` or `-(n + d)`, the band test of the spec, `log1pl(diff / d)` inside, `logl(|n| / d)` outside), the kernel as the spec's lines (`require(a.numerator() != 0)`, the cast branch, the Complex for a negative numerator), the `to_value` overload, and `Trait::RationalFinal` (one line of why beside it, as the other traits have) with the `Ln` row wrapped in `with_trait` and the catch rethrowing for it. `kernel_arms` finds the Rational arm from the signature. `ln(0)` stays held by `e^{ln(0)}` in the error table (`:898`), which evaluates it.
- [ ] **Step 4:** `make native-build && make native-test`, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: all pass.
- [ ] **Step 5: Measure.** `scripts/native_probe apply ln int:3 --time 2000` and `scripts/native_probe apply ln int:-2 --time 2000`; neither slower than the Baseline by more than noise. Paste both lines in the report.
- [ ] **Step 6: Commit (approval first).** `make cpp-format && make py-lint-fix`; show the diff; on approval stage the eight files by name, `fix/calc: ln of a fraction from its exact parts, negatives included`.

### Task 2: the `Log` exact retry

**Files:**
- Modify: `src/native/lib/parser/pub/ops.hpp` (`detail`, beside `exact_power`; the `Log` row)
- Test: `tests/py/e2e/test_eval_e2e.py`, `src/native/tests/unit/test_eval.cpp`

**Interfaces:**
- Consumes: `log_fraction` (Task 1).
- Produces: `std::optional<Value> detail::exact_log(const Calculator &c, std::span<const Value> args)`, on the `Log` row through `with_exact_retry`.

- [ ] **Step 1: Write the failing rows.**
  - `ROOT_CASES`, ulps 0: `log(1000000000000000001/1000000000000000000)` `4.342944819032518e-19`; `log(-1000000000000000001/1000000000000000000)` `complex(4.342944819032518e-19, 1.3643763538418414)`; `log(-1)` `complex(0.0, 1.3643763538418414)`; `log(-1000)` `complex(3.0, 1.3643763538418414)`; `log(11)` `1.0413926851582251`; `log(11/19)` `-0.23736091579460392`.
  - `range_promotion_value_cases` (`test_eval.cpp:732`), ids starting `log ::`: `{OpId::Log, {Value{Rational(1000000000000000001, 1000000000000000000)}, Value{Rational(2)}}}` → `Value{1.4426950408889633e-18}`; `{OpId::Log, {Value{Rational(2)}, Value{Rational(1000000000000000001, 1000000000000000000)}}}` → `Value{6.931471805599453e+17}`; `{OpId::Log, {Value{Rational(4, 3)}, Value{Rational(3)}}}` → `Value{0.2618595071429149}`.
  - Two single `TEST_CASE`s with `EXPECT_THROWS` on `apply(c, OpId::Log, …, RAD)`, one line of reason each: `Rational(-5)` at base `Rational(1)` (today `inf+infi`, #301), `Rational(0)` at base `Rational(2)` (the `x != 0` of the `require`).
- [ ] **Step 2:** `make native-build && make native-test`, then the `root_correctly_rounded` e2e. Expected: every new row red but `log(11/19)` (right today through the cast; it fails a double implementation) and `log int:0 int:2` (throws today through the double path).
- [ ] **Step 3: Implement** `detail::exact_log` as the spec's three lines, in that order (`b.numerator() <= 0` gives nothing; the `require`; the value, with its base-ten branch on `b == Rational(10)`), reading both operands with `std::get<Rational>`, and wrap the `Log` row in `with_exact_retry`.
- [ ] **Step 4:** the commands of Step 2, then `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`. Expected: all pass, the golden `log(-1)` rows included (`pytest.approx`).
- [ ] **Step 5: Measure.** `scripts/native_probe apply log int:-2 --time 2000` and `scripts/native_probe apply log int:2 --time 2000`; neither slower than the Baseline by more than noise. Paste both lines in the report.
- [ ] **Step 6: Commit (approval first).** `make cpp-format && make py-lint-fix`; show the diff; on approval, `fix/ops: log of a fraction and of a negative from its exact parts`.

### Task 3: docs

**Files:**
- Commit: the spec, this plan, `docs/superpowers/findings/log-near-one.md`, `macos-regressions.md`, `exact-zero-rerun.md`, `real-root.md`, `README.md`.

- [ ] **Step 1:** Put the Baseline and the timings of Task 1 Step 5 and Task 2 Step 5 into `log-near-one.md` with the date and commit.
- [ ] **Step 2: Commit (approval first).** Show `git diff --stat` and the diff; on approval stage the files by name, `docs/superpowers: log near one spec, plan and findings`.
