# Big integer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A whole number past int64 is a `BigInt` (`boost::multiprecision::cpp_int`) arm of `tcalc::Value` and `CollectionItem`, exact up to `kMaxIntBits`, so #352's rows keep every digit.

**Architecture:** The arm sits beside `BigReal` in `types.hpp` and `value.hpp`; `to_value(const BigInt &)` is the one narrowing out of a kernel (int64 when it fits, `BigInt` within the bound, master's BigReal past it). `Calculator` gets `BigInt` overloads, which `kernel_arms` picks up by probing; `coerce` lifts whole operands into the arm, each op's `RetryArmRule` names it for an int64 overflow, and `apply`'s catch lifts a refused `BigInt` to BigReal, master's arm, through the tail it already has.

**Tech Stack:** C++20, Boost.Multiprecision 1.90 (`cpp_int`, `cpp_dec_float`), pybind11, Python 3.14, PySide6.

**Spec:** [2026-12-21-big-integer-design.md](../specs/2026-12-21-big-integer-design.md). Findings: [big-integer.md](../findings/big-integer.md).

## Global Constraints

- The rules in `docs/rules/ai/` hold for every task; the ones most at stake here are below.
- Branch: the human agent names it before Task 1. No commit by the assistant: each task ends by showing the diff, and the human agent commits it.
- Never an em dash, anywhere. Everything written into the repository is in English.
- No magic numbers: every literal past `0`, `1`, `2`, `100` is a named `constexpr` with a one-line why.
- Every native target builds clean with `-Wall -Wextra -Wconversion -Wsign-conversion -Wold-style-cast`; no `NOLINT`; clang-tidy is never run by the assistant.
- No silent narrowing: a `BigInt` leaves its arm only through `to_value`, `to_big`, `item_of` or a `convert_to` behind a range check.
- Existing code first: a task uses the TCalc helper, standard function or Boost function named in it, and adds no guard that the helper it calls already makes.
- A `BigInt` holds at most `kMaxIntBits` (16384) bits above its sign bit; past it an integer takes master's path, with no delay (spec, *The bound*).
- Nothing new goes into #275's mode on side; a case master answers stays answered the same (spec, *Next to the multiprecision mode*).
- Tests: a native case is a typed row with designated initializers in its file's table, run through `test_detail::with_case`; an `EXPECT_THROWS` row is a single test case with a one-line reason; an e2e case is a `param(..., id=...)` in `tests/py/e2e/test_eval_e2e.py`'s golden table; a unit test imports only the function it tests. BigInt and BigReal values in native rows are text.
- After every C++ change: `make native-build` (it regenerates the stubs). Before showing a diff: `make cpp-format` and `make py-lint-fix`.
- An existing test whose row pins master's BigReal for a whole result past int64 is updated to the `BigInt` value only when `scripts/probe ref` gives that integer; any other red row stops the task and goes to the human agent. A row updated twice is asked about.

## Review Focus

- The bound's edge: `2^{16384}` is a `BigInt`; `2^{16384}·2` is past it and gives master's `BigReal 2.3794629907144635301715186532560142615268893741930204749453496424665227102128e+4932`; `10^{5000}` and `1e5000` are `BigReal 1e+5000` at once. Owner: Task 2 (pow), Task 3 (mul) and Task 5 (literal).
- Signs: `mod(-2^{64},7)` is `int -2`, `intdiv(-2^{64},3)` `int -6148914691236517205`, `-9223372036854775808` `int -9223372036854775808` (truncation, as the int64 arm and `cpp_int` do). Owner: Task 2 and Task 10.
- Zero and one: `1^{10^{30}}` is `int 1`, `0^{10^{30}}` `int 0`, `(-1)^{10^{20}+1}` `int -1`; `2^{64}/0`, `mod(2^{64},0)`, `0^{-1}` and `(-1)!` are `Math error`, as on master. Owner: Task 2 and Task 4.
- A `BigInt` with no arm of its own beside a double: `mod(2^{150}·2^{150},1e1)` stays `needs multiprecision mode`; `mod(2^{5},1e1)` stays `float 2.0`; `2^{64}+i` is `BigComplex 18446744073709551616+i`. Owner: Task 3 and Task 6.
- Round trip: `format_result(group=False)` of `100!` and of `10^{20}` (`1e20`) reads back through the literal as the same `BigInt`. Owner: Task 10.

## Files

- `src/native/lib/types.hpp`: `BigInt`, `kMaxIntBits` (moved from `calc/internal/helpers.hpp:568`).
- `src/native/lib/value.hpp`: `Arm::BigInt`, the `Value` alternative, `past_int_bound`, `to_value`, `to_big`, `to_big_complex`, `decimal_text`, `integer_text` for `BigInt`.
- `src/native/lib/collection/collection.hpp`, `collection.cpp`: the `CollectionItem` alternative, `ScalarArm::BigInt`.
- `src/native/lib/calc/pub/calculator.hpp` and the kernel files beside each BigReal overload (`arithmetic.cpp`, `transcendental.cpp`, `combinatorics.cpp`, `trig.cpp`, `number_theory.cpp`, `statistic.cpp`): the `BigInt` overloads.
- `src/native/lib/calc/internal/helpers.hpp`: `item_of`, `whole_operand(const BigInt &)`, `factorial_within`, the BigReal bound.
- `src/native/lib/parser/pub/ops.hpp`, `parser/internal/helpers.hpp`: the probe, the retry rules, `num_den`.
- `src/native/lib/eval/eval.cpp`, `literal.cpp`, `exact.cpp`, `closed_forms.cpp`, `internal/closed_forms.hpp`: promotion, the literal, the exact paths, the limits.
- `src/native/python/bindings/bind_bigint.cpp` (new, one file per type, as `bind_bigreal.cpp`), `bindings.hpp`, `module.cpp`, `bind_eval.cpp`.
- `src/tcalc/ui/controller/utils.py`, `src/tcalc/core/utils.py`: `format_result`, `CalcValue`.
- `src/native/tools/probe/frame.hpp`, `docs/probe.md`: the `bigint:` operand.
- Tests: `src/native/tests/unit/test_eval.cpp`, `test_arithmetic.cpp`, `test_combinatorics.cpp`, `test_transcendental.cpp`, `test_trig.cpp`, `test_number_theory.cpp`, `test_statistic.cpp`, `test_collection.cpp`; `tests/py/e2e/test_eval_e2e.py`, `test_reductions_e2e.py`; the `format_result` unit test file (`grep -rln format_result tests/py/unit`).
- Docs: `docs/user-manual.md`, `docs/glossary.md`, `docs/architecture.md`, the findings file.

### Task 1: The arm

**Files:**
- Modify: `src/native/lib/types.hpp`, `value.hpp`, `collection/collection.hpp`, `calc/internal/helpers.hpp:568`, `calc/number_theory.cpp:64` (`rounded_big`), `:113` (`int_limit`), `:191` (`item_of`), every `std::visit` over `Value` or `CollectionItem` the build reports.
- Create: `src/native/python/bindings/bind_bigint.cpp`. Modify: `bindings.hpp`, `module.cpp`, `bind_eval.cpp`.
- Test: `src/native/tests/unit/test_eval.cpp`, `test_number_theory.cpp`.

**Interfaces:**
- Produces: `using BigInt = boost::multiprecision::cpp_int;` and `inline constexpr std::size_t kMaxIntBits = 16384;` at namespace scope in `types.hpp` (`calc_detail` keeps the name with `using ::kMaxIntBits;`; the three local `using BigInt` declarations in `number_theory.cpp`, `closed_forms.cpp`, `exact.cpp` go). `Arm::BigInt` appended before `Count`, `Value` gains `BigInt` at the same index, `CollectionItem` gains `BigInt`. In `value.hpp`:
  - `bool past_int_bound(const BigInt &n)`: `msb(|n|) > kMaxIntBits`; `int_limit()` goes into it. `msb(0)` throws (findings), so its callers ask it only of an integer past int64.
  - `Value to_value(const BigInt &n)`: the int64 arm when `n` fits, the `BigInt` within the bound, `to_big(n)` past it.
  - `BigReal to_big(const BigInt &n)`: `rounded_big`'s body, signed; `rounded_big` goes and its callers call `to_big`. `BigComplex to_big_complex(const BigInt &n)` through it.
  - `std::string decimal_text(const BigInt &n, int digits)`, as the int64 and Rational overloads, through `to_big`.
  - `std::string integer_text(const BigInt &n)`: `n.str()` with its trailing zeros written as `e<count>`, the cut made by `detail::mantissa_to_last_nonzero`.
  - `CollectionItem item_of(const BigInt &n)`: int64, the `BigInt` within the bound, `needs multiprecision mode` past it.
- Python: `calc_native.BigInt` with `__init__(text: str)`, `__str__` (every digit), `__repr__`; `calc_native.decimal_text(value: BigInt, digits: int)`, `calc_native.integer_text(value: BigInt)`. `bind_bigint` is registered before `bind_collection` and `bind_eval`, which use it (`module.cpp:23` order note).
- Pulled from Tasks 10 and 11 (human agent, 2026-12-21), since `make typecheck` and the result line need every arm of `Value` once it exists: `CalcValue` holds `calc_native.BigInt`; `format_result`'s `BigInt` path and its unit rows; the golden assertion compares a `"BigInt"` row's whole text, and the gcd and lcm rows that pinned a BigReal move there as `"BigInt"`; the probe's `bigint:` operand on both sides (`frame.hpp`, `rows.py`, `docs/probe.md`).
- Known until Task 3: a `BigInt` reaching `apply` has no rule yet, so `gcd(2^{265},2^{264})+1` is `RuntimeError: std::get: wrong index for variant` (findings).

- [ ] **Step 1: Write the failing native rows** in `test_eval.cpp`, a `to_value` table and a text table:
  - `"to_value :: BigInt that fits int64 narrows"`: `to_value(BigInt("-9223372036854775808"))` equals `Value{std::numeric_limits<std::int64_t>::min()}`.
  - `"to_value :: BigInt past int64 stays"`: `BigInt("18446744073709551616")` gives `Value{BigInt("18446744073709551616")}`.
  - `"to_value :: past the bound is master's BigReal"`: `BigInt(1) << (kMaxIntBits + 1)` gives `Value{BigReal("2.3794629907144635301715186532560142615268893741930204749453496424665227102128e+4932")}`.
  - `"integer_text :: trailing zeros as an exponent"`: `BigInt("100000000000000000000")` gives `"1e20"`; `BigInt("18446744073709551616")` gives `"18446744073709551616"`.
  - `"decimal_text :: BigInt at 20 digits"`: `BigInt("18446744073709551616")` gives `decimal_text(BigReal("18446744073709551616"), 20)`'s text.
  - In `test_number_theory.cpp`: `"item_of :: BigInt past int64 is a BigInt"` (`2^64` gives `CollectionItem{BigInt(...)}`); `"item_of :: past the bound needs multiprecision"`, a single `EXPECT_THROWS` case (reason: gcd's fold past the bound).

- [ ] **Step 2: Run to see them fail**

Run: `make native-build`
Expected: the build fails on the undeclared `BigInt` arm and functions.

- [ ] **Step 3: Implement the arm and the functions above**, then add the `BigInt` arm to each `std::visit` the build names, mirroring that visit's `BigReal` arm only where a test or the build demands it. `bind_bigint.cpp` follows `bind_bigreal.cpp`.

- [ ] **Step 4: Run to see them pass**

Run: `make native-build && make native-test`
Expected: the build is warning-free and the summary reports no failure; `stubs/calc_native.pyi` has a `BigInt` class and no raw C++ type.

- [ ] **Step 5: Show the diff** (`make cpp-format`, then `git diff --stat` and the diff) for the human agent to commit.

### Task 2: The arithmetic kernels

**Files:**
- Modify: `src/native/lib/calc/pub/calculator.hpp`, `calc/arithmetic.cpp` (or the file that holds each method's BigReal overload).
- Test: `src/native/tests/unit/test_arithmetic.cpp`.

**Interfaces:**
- Consumes: `BigInt`, `kMaxIntBits` (Task 1).
- Produces, all `const` members of `Calculator`, refusing with `CalculatorError` (`calc_detail::require` or `math_error`), so `apply`'s catch sees the refusal:
  - `BigInt add(const BigInt &, const BigInt &)`, `sub`, `mul`: the exact result.
  - `BigInt div(const BigInt &a, const BigInt &b)`: the quotient when `b` divides `a`, read from a new `calc_detail::trunc_div(BigInt, BigInt)` overload (`divide_qr`, both parts in one division); refuses a remainder, and `b == 0`, where `cpp_int` throws a `std::overflow_error` the catch does not see (findings).
  - `BigInt intdiv(const BigInt &, const BigInt &)`, `BigInt mod(const BigInt &, const BigInt &)`: the `.quot` and `.rem` of the same `trunc_div`, truncating as the int64 arm (`mod(-9,7)` is `-2`); `b == 0` refuses through a new `require_nonzero(BigInt)` overload, for the same reason.
  - `BigInt pow(const BigInt &base, const BigInt &exp)`: `boost::multiprecision::pow`. A base of `0`, `1` or `-1` at any exponent (`1^{10^{30}}`, an exponent past `unsigned`), `-1` by a new `odd_integer(BigInt)` overload; `0` to a negative exponent refuses (`0^{-1}`), any other negative exponent refuses (`2^{-64}`); past `kMaxIntBits` refuses, through `calc_detail::power_within_int_bound(base, exp)`, which `power_arg` in `exact.cpp` reads too in place of its log2 bound: a power already past it from its lowest bits (`msb(|base|)` times `exp`) is never built (`2^{16385}`), any other is built, at most twice the bound, and `past_int_bound` decides (`10^{5000}`). The upper estimate `msb + 1` would refuse `3^{10336}`, which is within the bound (implemented 2026-12-21).

- [ ] **Step 1: Write the failing rows**, one table of `BigInt (const BigInt &, const BigInt &)` calls with the method in the row (`id` as `"add :: ..."`):
  - `add(2^63, 2^63)` is `2^64`; `sub(0, 2^63)` is `-2^63`; `mul(2^32, 2^32)` is `2^64`.
  - `div(100!, 3)` is `31108738481314717560566412952088900163571989421460540489530987965072533331076638536313821325385506095417899306942407919417061736972288000000000000000000000000`.
  - `intdiv(-2^64, 3)` is `-6148914691236517205`; `mod(-2^64, 7)` is `-2`; `mod(3^200·3, 7)` is `6`.
  - `pow(3, 200)` is the 96 digits of `3^{200}`; `pow(1, 10^30)` is `1`; `pow(-1, 10^20+1)` is `-1`; `pow(0, 10^30)` is `0`; `pow(2, 16384)` is `2^16384`.
  - Single `EXPECT_THROWS` cases, each with its reason: `div(100!, 101)` (not whole), `div(2^64, 0)`, `mod(2^64, 0)` and `intdiv(2^64, 0)` (zero divisor), `pow(2, -64)` and `pow(0, -1)` (negative exponent), `pow(2, 16385)` (past the bound from its lowest bits), `pow(10, 5000)` (past it once built); `pow(2^64, 0)` is `1`; `pow(3, 10336)` is built (its residue mod 1000000007 is 801633402, `scripts/probe ref`).

- [ ] **Step 2: Run to see them fail**

Run: `make native-build`
Expected: the build fails on the missing overloads.

- [ ] **Step 3: Implement the overloads.**

- [ ] **Step 4: Run to see them pass**

Run: `make native-build && make native-test`
Expected: no failure. No op probes the `BigInt` arm yet (Task 3 adds the probe), so nothing else changes.

- [ ] **Step 5: Show the diff.**

### Task 3: Promotion

**Files:**
- Modify: `src/native/lib/parser/pub/ops.hpp` (`kernel_arms` at `:860`, `retry_in_big` at `:1095`, `power_retry_arm` at `:1100`, the Mul, Div, Pow, Pow10, Fact and Gamma rows), `src/native/lib/eval/eval.cpp` (`lift_to_big` at `:102`, `coerce` at `:312`, `apply` at `:420`).
- Test: `src/native/tests/unit/test_eval.cpp` (the `ApplyValueCase` tables at `:789`, the `CoerceArmCase` table, an `EvalCase` table).

**Interfaces:**
- Consumes: Task 1 and Task 2.
- Produces:
  - `kernel_arms` probes `BigInt` (`arm_bit(Arm::BigInt)`); no implicit conversion leaves `cpp_int` (findings), so the probe has none of int64's false positives.
  - `bool all_whole(std::span<const Value> args)` in `ops.hpp`'s `detail`, from `to_rational` and `calc_detail::whole`: every operand an int64, a `BigInt` or a Rational of denominator 1.
  - `retry_in_big` returns `Arm::BigInt` when `all_whole`, else `Arm::Big`. `power_retry_arm(std::span<const Value> args, const Rational &exp)`: `Arm::BigInt` when `all_whole`, `Arm::Big` when only `exp` is whole, `Arm::Double` otherwise; the Pow, Pow10, Fact and Gamma rows pass their args. Mul and Div get `with_retry_arm` with a rule that returns `Arm::BigInt` when `all_whole`, else `Arm::Double`, the value that already sends the catch to `exact_retry` (`exact_product`, `exact_quotient`).
  - `Value lift_to_big_int(const Value &v)` beside `lift_to_big`, in its shape: an int64, a whole Rational or a `BigInt` as a `BigInt`.
  - `to_big(const BigInt &)` returns `BigReal(0)` for a zero: the catch lifts the divisor of `2^{64}/0` through it, and `msb(0)` throws (findings). Its row, `to_big(BigInt(0))` is `BigReal(0)`, goes in the `to_big` test with the input named.
  - `coerce`: the `BigInt` rule of the spec's *Promotion*, first after the Collection check. Where the op has no `BigInt` arm or an operand is not whole, each `BigInt` goes through `lift_to_big` and the ladder below runs as it does for a BigReal.
  - `apply`: `past_line` also reads an arriving `BigInt` past $10^{72}$ (`calc_detail::past_exact_digits`) when `coerce` has left no `BigInt` among the dispatch args. In the catch: dispatch args holding a `BigInt` go through `lift_to_big` and fall into the tail the catch already has (`promote_complex`, then the kernel, `eval.cpp:547`); a retry arm of `Arm::BigInt` returns `apply(c, id, <args through lift_to_big_int>, unit)`, as `apply` already calls itself (`eval.cpp:460`, `:470`, `:479`), so a second refusal lands in BigReal through the same catch.

- [ ] **Step 1: Write the failing rows.** Update `"pow(2, 64) overflows the exact arm into BigReal"` (`test_eval.cpp:801`) to `"pow(2, 64) overflows the exact arm into BigInt"` with `Value{BigInt("18446744073709551616")}`, then add:
  - `ApplyValueCase`: `Add {int64 INT64_MAX, int64 1}` is `BigInt("9223372036854775808")`; `Mul {Rational(9223372036854775807), Rational(2)}` is `BigInt("18446744073709551614")`; `Pow {Rational(2), Rational(62)}` is `Value{std::int64_t{4611686018427387904}}`; `Pow10 {Rational(19)}` is `BigInt("10000000000000000000")`; `Mul {BigInt(2^16384), BigInt(2)}` is master's BigReal of `2^{16385}`.
  - `ApplyValueCase`: `Div {BigInt(100!), Rational(3)}` is the `BigInt` of `100!/3`; `Div {BigInt(100!), Rational(101)}` is the BigReal master gives for `100!/101`.
  - `ApplyValueCase`: `Percent {BigInt(10^22)}` is `BigInt(10^20)`; `Sqr {Rational(4294967296)}` is `BigInt("18446744073709551616")`; `Recip {BigInt(2^64)}` is master's BigReal `2^-64`; `Negate {BigInt(2^63)}` is `int64 INT64_MIN`.
  - `ApplyRejectCase` (single case, reason: the low digits a double divisor reads): `Mod {BigInt(2^300), 10.0}` throws `needs multiprecision mode`.
  - `ApplyArmCase`: `Add {BigInt(2^64), Complex(0, 1)}` lands on `Arm::BigCx`.
  - `CoerceArmCase`: `{BigInt(2^64), Rational(3)}` for Add lands on `Arm::BigInt`; `{BigInt(2^64), Rational(1, 3)}` lands on `Arm::Big`.
  - `EvalCase` from text: `"mod(3^{200}·3,7)"` is `int64 6`; `"mod(100!·7+3,7)"` is `int64 3`; `"mod(2^{150}·2^{150},999999937)"` is `int64 868378523`; `"intdiv(3^{200}·3,3)"` is the `BigInt` `3^{200}`; `"3^{200}/3^{199}"` is `int64 3`; `"gcd(2^{265},2^{264})+1"` is the `BigInt` `2^{264}+1` (a RuntimeError after Task 1).
  - `ApplyValueCase`, master's value for the same number as a whole BigReal: `Mod {BigInt(32), 10.0}` is `Value{2.0}`; `Add {BigInt(2^64), 0.1}` is `BigReal("18446744073709551616.1")`.
  - Pins, Rational operands that master answers the same and must keep answering: `Pow {Rational(2), Rational(-64)}` is master's BigReal `2^-64`; `Pow {Rational(10), Rational(5000)}` is `BigReal("1e5000")`.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on every new row but the two pins; a `BigInt` operand reaches a `coerce` that has no rule for it yet.

- [ ] **Step 3: Implement the probe, the rules, `all_whole`, `lift_to_big_int`, `coerce` and `apply` as above.**

- [ ] **Step 4: Run to see them pass, then the e2e file**

Run: `make native-build && make native-test && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: native passes. The e2e rows that pin a BigReal for a whole result past int64 (`pow-large-exp-exact`, `2^309`, and any other) are red; each is updated to `"BigInt"` with the integer `scripts/probe ref` gives, by the Global Constraints rule, and the run is green.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-21):**
- `all_whole` is in `value.hpp`, not `ops.hpp`'s `detail`: `eval.cpp` reads it too and calls nothing in `ops::detail`.
- `promote_big` skips its lift where the op has a `BigInt` arm and `all_whole` (human agent, 2026-12-21): without it `2^{1830}` and `10^{308}` never reach the exact kernel. `0^{n}` then is an exact `Rational 0`.
- `Mul {BigInt(2^16384), BigInt(2)}` is `BigReal("2.3794629907144635301715186532560142615268893741930204749453496424665227163609e+4932")`; `Mod {BigInt(32), 10.0}` is master's `BigReal(2)` (`scripts/native_probe apply mod big:32 dbl:10`), not `2.0`.
- `"mod(100!·7+3,7)"` moves to Task 4: `100!` is a BigReal until the factorial's `BigInt` kernel.
- Pulled forward to make the e2e file green, as written in their tasks: Task 6's exact paths (`value_from_big_rational`, the real-first root rewrite, the #263 whole root through `apply`, `ExactFraction` and `num_den`, `whole_operand(BigInt)`, the `mod_rule` bridge, and `exact_divisor` reading a `BigInt` divisor, which the plan did not name: `mod(2^{300},3^{100})` was `needs multiprecision mode`), Task 7's trig overloads and Task 8's collection arm, with `ScalarArm::BigComplex` for a BigInt beside a complex (`mean([2^{64},i])` crashed without it). Their rows are in this task's commits; `(2^{64})^{1/2}` waits for Task 4's root.
- The e2e rows whose type changed moved to the golden table with the new type (human agent, 2026-12-21).

### Task 4: Roots, logs, rounding and combinatorics

**Files:**
- Modify: `src/native/lib/calc/pub/calculator.hpp`, `calc/transcendental.cpp`, `calc/combinatorics.cpp:86`, `:96`, the file of `trunc`, `floor`, `ceil`; `calc/internal/helpers.hpp` (`factorial_within`, the BigReal bound); `eval/exact.cpp:313` (`exact_factorial` calls `factorial_within`), `:512` (`held_literal` reads the moved bound); `value.hpp:355` (`to_value` of a variant).
- Test: `src/native/tests/unit/test_transcendental.cpp`, `test_combinatorics.cpp`, `test_eval.cpp`.

**Interfaces:**
- Consumes: Tasks 1, 2, 3.
- Produces, `const` members of `Calculator` refusing as in Task 2:
  - `BigInt sqrt(const BigInt &)`, `BigInt cbrt(const BigInt &)`, `BigInt root(const BigInt &a, const BigInt &degree)`: `calc_detail::exact_int_root` (`calc/internal/helpers.hpp:384`), refusing when it returns `nullopt`; it already declines a degree `<= 0` and an even root of a negative, and the overloads add no guard of their own. `root`'s degree narrows to `long long` only when it fits; one that does not refuses.
  - `BigInt log(const BigInt &a, const BigInt &base)`: `calc_detail::exact_int_log`, refusing on `nullopt`.
  - `BigInt trunc(const BigInt &)`, `floor`, `ceil`: the integer.
  - `std::optional<BigInt> factorial_within(std::int64_t n)` in `calc_detail`: `exact_factorial`'s loop moved, `nullopt` below zero and past `kMaxIntBits`. `BigInt fact(const BigInt &)` and `BigInt gamma(const BigInt &)` (`(n-1)!`) refuse when it returns `nullopt` (`(-1)!`, `2000!`).
  - `held_literal`'s `kBuiltBelow` (`eval/exact.cpp:512`, $2^{kMaxIntBits+1}$ in BigReal) moves into `calc_detail` beside `past_exact_digits`; `held_literal`, `choose` and `permute` read it.
  - `std::variant<BigInt, BigReal> choose(long long, long long)` and `permute`: master's BigReal as computed today; below the moved bound, the exact `k`-step `cpp_int` product instead.
  - `to_value(const std::variant<double, Complex> &)` becomes `template <class... T> Value to_value(const std::variant<T...> &)`.
  - `coerce` (`eval/eval.cpp`): an op with a `BigInt` arm and no Rational arm whose whole operands include one past $2^{53}$ (`past_exact_int`) lifts them to `BigInt` (decision 2026-12-21).

- [ ] **Step 1: Write the failing rows** (kernel tables, then `ApplyValueCase` rows through `apply`):
  - `sqrt(2^64)` through `apply` is `int64 4294967296`; `sqrt((100!)^2)` is the `BigInt` `100!`; `root(2^300, 3)` is the `BigInt` `2^100`.
  - `log(10^20, 10)` through `apply` is `int64 20`; `log(3^101, 3)` is `int64 101`.
  - `floor(BigInt 10^20)` is the `BigInt`.
  - `fact(Rational(100))` through `apply` is the `BigInt` `100!`; `fact(Rational(21))` is `BigInt("51090942171709440000")`.
  - `choose(100, 50)` is `BigInt("100891344545564193334812497256")`.
  - `trunc(int64 4611686018427387905)` through `apply` is `int64 4611686018427387905`; `sin(int64 4611686018427387905)` in RAD through `apply` is `BigReal("-0.97830074185441864170250693006314680622369361661492756404495938958101186381106713")` (flint, `scripts/probe ref`), compared to BigReal's digits.
  - Pins that hold after Task 3, the `BigInt` lifted to BigReal for want of an arm, and must keep holding: `sqrt(2^65)` and `log(2^64, 10)` through `apply` are master's BigReal; `floor(int64 5)` stays `Value{5.0}` and `sin(int64 5)` a double; `fact(Rational(2000))` and `choose(1000000000000000000, 500000000000000000)` are master's BigReal; `fact(Rational(-1))` through `apply` is a single `EXPECT_THROWS` case (reason: master's `Math error`).

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on every new row but the pins.

- [ ] **Step 3: Implement the overloads, the moves and the variant `to_value`.**

- [ ] **Step 4: Run to see them pass**

Run: `make native-build && make native-test && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: green, with red e2e pins handled as in Task 3.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-21):**
- The BigReal bound is `past_int_bound(const BigReal &)` in `value.hpp`, an overload beside the `BigInt` one, not a new name in `calc_detail`: one bound, two operand types.
- The root, log, rounding and factorial kernels share `test_arithmetic.cpp`'s `BigInt` tables (one for each signature), not new tables in `test_transcendental.cpp` and `test_combinatorics.cpp`. The rows that come back BigReal (`sqrt(2^65)`, `log(2^64, 10)`, `fact(2000)`, choose past the bound) are `Arm` rows: a BigReal compared exactly fails on its guard digits.
- The 2^53 rule in `coerce` (decision 2026-12-21) moved `sin(-9223372036854775807-1)` in DEG from the double arm to BigReal, flint's value.
- Two regressions this task made, fixed in it: `0⌄(-2)` was `nan` (`exact_power` refuses a zero base), and `nCr(2^{62}+1,1)`, a whole Rational, was an error since Task 3 (`coerce`'s int64 stage reads it). Findings.
- `(2^{64})^{1/2}` is `Rational 4294967296`, as `(8)^{1/3}` is `Rational 2/1`; the spec's row says so.
- `"mod(100!·7+3,7)"` is in `test_eval.cpp`'s `EvalCase` table, from Task 3.
- Performance (human agent, 2026-12-22, measured in a Release scratch build against master ed970c5): `past_int_bound(const BigInt &)` reads `msb(|n|)` as Task 1's interface says, not a comparison with a 16385-bit bound negated on every call (39 ns a call, most of `25!`). `factorial_within` multiplies a product tree (`product_within`, leaves of `kProductLeafSpan` = 32 factors) instead of one factor at a time: `1754!` 125 to 36 µs in the kernel. `3400!`, whose upper half passes the bound first, pins the tree's right-half refusal.

### Task 5: The literal

**Files:**
- Modify: `src/native/lib/eval/literal.cpp:226` (`lift_imaginary`), `:239` (`literal_value`).
- Test: `src/native/tests/unit/test_eval.cpp:1251` (`literal_cases`).

**Interfaces:**
- Consumes: `BigInt`, `to_value(const BigInt &)`, `to_big_complex(const BigInt &)` (Task 1); the arms of Tasks 2 to 4, which the literal's `BigInt` reaches in every existing expression.
- Produces: `literal_value` gives the int64 arm, a `BigInt`, or master's value, by the spec's *The literal*. A file-local `constexpr long long kMaxIntDigits`, the power of ten of the leading digit past which no integer is within the bound, derived from `kMaxIntBits` through `std::numbers`; the guard reads `leading_power(text)` (`literal.cpp:158`) against it.

- [ ] **Step 1: Write the failing rows** in `literal_cases`:
  - `"1e16"` gives `Value{std::int64_t{10000000000000000}}`; `"0e20"` gives `Value{std::int64_t{0}}`; `"1e+16"` gives the same as `"1e16"`.
  - `"1e20"` gives `Value{BigInt("100000000000000000000")}`; `"100000000000000000000"` gives the same.
  - `"9223372036854775808"` gives `Value{BigInt("9223372036854775808")}`.
  - `"93326215443944152681699238856266700490715968264381621468592963895217599993229915608941463976156518286253697920827223758251185210916864e24"` gives `Value{BigInt(<the 158 digits of 100!>)}`.
  - `"1e4931"` gives a `BigInt` (an `ArmCase` row); `"1e20i"` gives `Arm::BigCx` (an `ArmCase` row).
  - A point with a whole value past int64 (decision 2026-12-21): `"1.5e19"` gives `Value{BigInt("15000000000000000000")}`; `"1.5e20"` gives `Value{BigInt("150000000000000000000")}`; `"10000000000000000000.0"` gives `Value{BigInt("10000000000000000000")}`.
  - Pins, as master: `"1e5000"` gives `Value{BigReal("1e5000")}`; `"1e5000000000"` gives `Value{BigReal("1e5000000000")}`, at once; `"1.5e3"` gives `Value{Rational(1500)}`; `"1e-1"` gives `Value{0.1}`; `"1.0e16"` gives `Value{Rational(10000000000000000)}`; `"10000000000000000000.5"` gives `Value{BigReal("10000000000000000000.5")}`.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on the `1e16`, `0e20`, `1e+16`, `1e20`, `100000000000000000000`, `9223372036854775808`, `…e24`, `1e4931`, `1e20i`, `1.5e19`, `1.5e20` and `10000000000000000000.0` rows; the pins pass.

- [ ] **Step 3: Implement the integer path** in `literal_value`: for no point and no negative exponent, and for a point whose value is whole past int64, the int64 when `from_chars` and `exact_rational`'s `__int128` bound hold it; otherwise, when `leading_power` is within `kMaxIntDigits`, the digits as `cpp_int` times `boost::multiprecision::pow(BigInt(10), power)`, returned through `to_value`; past `kMaxIntDigits`, master's branch as it is. `lift_imaginary` takes a `BigInt` through `to_big_complex`.

- [ ] **Step 4: Run to see them pass, then the e2e file**

Run: `make native-build && make native-test && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: green, red e2e pins handled as in Task 3.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-22):**
- `literal_value` reads the int64 of digits with an exponent of zero or more from `exact_rational`, as the dotted branch does, and a zero at any power (`0e20`). A whole value past int64 is built by `whole_value` from `mantissa_digits` and `leading_power`, the helpers `real_double_or_big` reads. Within int64 a point and a negative exponent keep master's reading.
- A literal that the tests used as a user-written double (`1e300`, `1e1`, `93e0`, `1.7976931348623157e308`) is now the integer it writes; those rows take its exact type (human agent, 2026-12-22). #240's two pins are written with a double the user can still type (`9007199254740993+1e-1`) and moved to the strict `ROOT_CASES` table, since the golden table's `float` check accepts an int or a Rational. The spec's `1e1` rows changed with them; the double reading stays in a row with `100e-1`.
- No `kMaxIntDigits`: the bound is `kMaxIntBits` alone, through `power_within_int_bound` (Task 2), which builds no `10^power` past its estimate.
- `mod(1e100,3e-308)` is `needs multiprecision mode`, as `mod(10^{100},3e-308)` is on master. The 85-digit literal rows that needed the mode (`mod(1…1,7)`, `sin(1…1)`) answer exactly.

### Task 6: The exact paths that read a BigReal

**Files:**
- Modify: `src/native/lib/eval/eval.cpp:434` (#263), `:450` (real-first), `:487` (`ExactFraction`); `parser/internal/helpers.hpp:50` (`num_den`); `calc/number_theory.cpp` (`whole_operand`); `calc/internal/helpers.hpp:590`; `eval/exact.cpp:596` (`mod_rule`); `eval/closed_forms.cpp:161` (`value_from_big_rational`).
- Test: `src/native/tests/unit/test_eval.cpp`.

**Interfaces:**
- Consumes: Tasks 1 to 5.
- Produces: `num_den` reads a `BigInt` as `{to_big(n), BigReal(1)}`; `ExactFraction` fires for a `BigInt` beside a fraction as for a BigReal; the real-first rewrite takes a `BigInt` base as it takes a BigReal one; the #263 branch, for a whole root, returns `apply(c, id, {Value{BigInt(root)}, Value{BigInt(p)}}, unit)` and keeps master's BigReal power for a fractional root; `BigInt whole_operand(const BigInt &n, const char *)` (the magnitude), which `int_operand` picks up through its `requires`; `mod_rule` bridges an integer below $10^{72}$ with `to_value(*n)`; `value_from_big_rational` returns `to_value(numerator)` for a whole value.

- [ ] **Step 1: Write the failing rows** (`EvalCase` rows from text, so the exact layer and the walk run):
  - `"3^{40}·(1/3)"` is `BigReal("4052555153018976267")`.
  - `"(2^{64})^{1/2}"` is `int64 4294967296`; `"8^{100/3}"` is `BigInt("1267650600228229401496703205376")`.
  - `"gcd(3^{100}·3^{100},6)"` is `int64 3`.
  - `"mod(2^{100},7)"` is `int64 2` (the `mod_rule` bridge; master gives `BigReal 2`).
  - Pins, as master: `"mod(2^{5},1e1)"` is `Value{2.0}`; `"(8/27)^{100/3}"` is `BigReal("2.459654426579829269243793995939095398017203211230619697739095096354796202415134e-18")`.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on every new row but the pins: `3^{40}·(1/3)` comes out a hair under the integer (the `BigInt` reaches `coerce` and is multiplied by a rounded `1/3`), gcd is `integers_only` (no `whole_operand` for a `BigInt`), `mod(2^{100},7)` is `BigReal 2`.

- [ ] **Step 3: Implement the changes.**

- [ ] **Step 4: Run to see them pass**

Run: `make native-build && make native-test && PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: green.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-22):** the code came with Task 3. Its rows were pins: `3^{40}·(1/3)`, `(2^{64})^{1/2}` (a `Rational`, as the spec's row says), `gcd(3^{100}·3^{100},6)`; `mod(2^{100},7)` and `(8/27)^{100/3}` were in already, and `mod(2^{5},1e1)` is `Rational 2` since Task 5.

### Task 7: Trig of a BigInt

**Files:**
- Modify: `src/native/lib/calc/pub/calculator.hpp`, `calc/trig.cpp` beside the BigReal trig overloads. `eval/exact.cpp` (`angle_of`) and `kWideBits` stay as they are (spec, *Exact paths*, *The bound*).
- Test: `src/native/tests/unit/test_trig.cpp`, `test_eval.cpp`.

**Interfaces:**
- Consumes: Tasks 1 and 3.
- Produces: `BigReal sin(const BigInt &, AngleUnit)`, `cos`, `tan`, and `BigComplex polar(const BigInt &, AngleUnit)`. In DEG and GRAD the whole turns come off in `cpp_int` (`n % turn`, `calc_detail::turn_of`) and the rest goes to the BigReal overload, as `angle_of` does past $10^{72}$. In RAD, `calc_detail::wide_sin_cos(const cpp_int &)` and `calc_detail::trig_of`, and `calc_detail::big_complex(h.cos, h.sin)` for `polar`, as `angle_of` does.

- [ ] **Step 1: Write the failing rows** (`EvalCase` rows with the unit in the row, or the unit table the file uses):
  - RAD: `"sin(2^{150}·2^{150})"` is `BigReal("0.977262521069356777174045133872490241729942002492817437137082677873957514")`, the same path as master's `sin(2^{300})`.
  - DEG: `"sin(2^{150}·2^{150})"` is `BigReal("0.69465837045899728665640629942268622991981352598618623378962368920012308595299452")`.
  - Pins, as master: `"sin(2^{300})"` RAD and DEG as above; `"sin(2000!)"` is `needs multiprecision mode`; RAD `"sin(10^{20})"` is master's `BigReal -0.64525128526578084420581171131252300740690419668689711830311700652742747992128881` within BigReal's 50 digits (a `tol` row). After Task 3 it passes through the lift to BigReal; after this task the `BigInt` reads it with `wide_sin_cos`, whose guard digits may differ from the BigReal kernel's, which only the run shows.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on the computed `2^{150}·2^{150}` rows, with `needs multiprecision mode` (Task 3's line reads the lifted `BigInt`); the pins pass.

- [ ] **Step 3: Implement the overloads.**

- [ ] **Step 4: Run to see them pass**, then `make py-benchmark` restricted to the trig and mod groups (`-k`), against master's numbers.

Expected: green; the benchmark numbers are pasted in the task report.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-22):** the overloads came with Task 3. The rows are `TRIG_BIG_CASES` rows in `test_eval_e2e.py` (flint's value within 1 ulp, RAD and DEG): `sin(2^{150}*2^{150})`, `sin(2^{300})`, `sin(10^{20})`; `sin(2000!)` was a native row already. `tests/benchmark/perf` has no trig or mod group, so Step 4's benchmark has nothing to run; the Release probe timings in findings/big-integer.md stand in for it.

### Task 8: Collections

**Files:**
- Modify: `src/native/lib/collection/collection.hpp:49`, `collection.cpp:17`, `:94`; `calc/statistic.cpp` (`sum_scalar` `:261`, `prod_scalar` `:288`, `median_scalar` `:241`, `mean_pair` `:117`, `mean_scalar`, `variance_scalar`, `minmax_scalar`).
- Test: `src/native/tests/unit/test_statistic.cpp`, `test_collection.cpp`.

**Interfaces:**
- Consumes: Task 1.
- Produces: `ScalarArm::BigInt`; `compute_target_arm` and `promote_item` by the spec's *Collections*; each `X_scalar<BigInt>` instantiates. sum and prod of int64 items that overflow return a `BigInt` item (the `__int128` sum as `BigInt`, the product rerun in `BigInt` where `rerun_wide` runs BigReal today). `mean_pair<BigInt>`: the `BigInt` when the sum is even, else BigReal. A `BigInt` item becomes a `Value` through `to_value(const BigInt &)`, which narrows (`to_value(const CollectionItem &)` visits into it).

- [ ] **Step 1: Write the failing rows:**
  - `sum([9223372036854775807, 1])` is `BigInt("9223372036854775808")`; `prod([4294967296, 4294967296])` is `BigInt("18446744073709551616")`.
  - `sum([2^64, -2^64])` is `int64 0`; `max([2^64, 1])` is the `BigInt` `2^64`; `median([2^64, 1])` is `BigReal("9223372036854775808.5")`; `median([2^64, 2^64+2])` is the `BigInt` `2^64+1`; `mean([2^64, 1])` is a BigReal (`ArmCase`).
  - `compute_target_arm` of `{int64, BigInt}` is `ScalarArm::BigInt`; of `{BigInt, double}` is `ScalarArm::BigReal`.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL on the new rows.

- [ ] **Step 3: Implement the arm in the collection and the reducers.**

- [ ] **Step 4: Run to see them pass**

Run: `make native-build && make native-test && PYTHONPATH=src python -m pytest tests/py/e2e/test_reductions_e2e.py -q`
Expected: green, red pins handled as in Task 3.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-22):** the arm and the reducers came with Task 3 (`test_statistic.cpp`'s `int64_reduce_cases`, `test_collection.cpp`'s `target_arm_cases`); `sum([2^{64},-2^{64}])` is a golden row (`int 0`). The lists and int64 means past $2^{53}$ (#322) came with the #240 decision.

### Task 9: Iterated limits and closed forms

**Files:**
- Modify: `src/native/lib/eval/eval.cpp:894` (`require_integer`), `:953` (`iterate`); `eval/internal/closed_forms.hpp:52`, `:55`, `:75`; `eval/closed_forms.cpp` (`faulhaber_sum` `:120`, `:140`, `geometric_sum_exact` `:874`, `geometric_sum_real` `:906`, `periodic_reduced` `:983`, `periodic_trig_sum` `:1086`, `trig_sum` `:1150`, `try_closed_form` `:1213` and the product forms in it).
- Test: `src/native/tests/unit/test_eval.cpp` (the iterated tables).

**Interfaces:**
- Consumes: Tasks 1 to 6.
- Produces: `BigInt require_integer(const Value &, std::string_view op_name)` (a whole BigReal read by `whole_int64`, as on master). `try_closed_form(kind, rpn, var, const BigInt &first, const BigInt &last, calc, unit)` and every function listed take `const BigInt &` limits; the `uint64` spans become `BigInt`; a guard that reads a limit's size reads the `BigInt`, and no guard is added. `iterate`'s brute loop is one body, a function template over the counter type: `std::int64_t` while both limits fit, as today (`Value{Rational(m)}` bound to the variable), and `BigReal` past int64 (the BigReal bound to it), with the same `check_deadline` stride and the same restore; a limit past $10^{72}$ (`calc_detail::past_exact_digits`) is `needs multiprecision mode` (spec decision).

- [ ] **Step 1: Write the failing rows:**
  - `"\sum_{n=1}^{1.5e19} n"` is `BigInt("112500000000000000007500000000000000000")`.
  - `"\sum_{n=1}^{1e16} n"` is `BigInt("50000000000000005000000000000000")`; `"\sum_{n=1}^{10000000000000000000} n"` is `BigInt("50000000000000000005000000000000000000")`.
  - `"\sum_{n=10000000000000000000}^{10000000000000000002} n"` is `BigInt("30000000000000000003")`.
  - `"\prod_{n=1}^{10000000000000000000} 1"` is `int64 1`.
  - Pins: the existing iterated rows, `INT64_MAX` limits included.

- [ ] **Step 2: Run to see them fail**

Run: `make native-build && make native-test`
Expected: FAIL with `Sum limits must be whole numbers.` on the new rows.

- [ ] **Step 3: Implement the limits and the loop template.**

- [ ] **Step 4: Run to see them pass**, then the iterated benchmarks (`make py-benchmark`, `-k` on the iterated groups) against master.

Expected: green; no group slower than master's numbers beyond their run-to-run spread, pasted in the report.

- [ ] **Step 5: Show the diff.**

**As done (2026-12-22):**
- `\prod_{n=1}^{10000000000000000000} 1` is `Product range is too large to compute.`, not `int64 1`: the constant product's `kMaxIterations` guard throws for it, as it does on master for `\prod_{n=1}^{9223372036854775807} 1`. The guards keep their meaning and read the `BigInt` (`count > kMaxIterations`; the geometric product's count must be an int64 exponent).
- `\sum_{n=1}^{10^{19}} n` was a reject row (`Sum limits must be whole numbers.`); it is the `BigInt` `50000000000000000005000000000000000000` now.
- The 10^72 row uses `1/n`: `mod(n,7)` already throws past 10^72 by itself, so it did not go red without the check; with `1/n` the counter rounds and the loop never ends.
- `periodic_trig_sum`'s guard for a span of `UINT64_MAX` went with the `uint64` count it guarded.
- `to_double(const BigInt &)` joins value.hpp's narrowing overloads: `to_double(to_big(n))` made `\sum_{n=1}^{1000} sin(πn/3)` (DEG, `trig_sum`) 93% slower than master.
- Benchmarks: the in-place build is Debug, so the iterated rows were timed with Release probes against master (findings/big-integer.md).
- After Gemini's review (human agent, 2026-12-22):
  - the brute counter past int64 is a `BigInt`, not a BigReal, and the 10^72 rule went;
  - `trig_sum` takes a rational slope from the argument's polynomial and computes every angle exactly (`exact_angle_trig`, `trig_at`, `exact_slope_trig_sum`); a sampled slope past int64 is `needs multiprecision mode`;
  - `geometric_sum_real` takes its end powers through `Pow`;
  - the symbolic polynomial sum multiplies its symbols over the exact rational part;
  - `scalar_half_turns` returns exact half turns, so a large phase in degrees stays exact;
  - `to_double(const BigInt &)` went: it made `real_value` read a `BigInt` argument as a double;
  - `periodic_trig_sum` reads its period split from `trunc_div`;
  - #359 and #360 were opened.
- After the second Gemini review (2026-12-22): the int64 brute counter went (no red test, no measured gain), `value_from_scalar` reads through `with_symbols`, `with_symbols` returns a `Value`, the angle-sum identity is one helper, `exact_angle_trig` takes its whole part from `trunc_div`, and `trig_sum`'s near-full-turn branch got its row (`\sum_{n=1}^{3} cos(180*√(2)*√(2)*n)` in DEG is `3.0`, `6.523076364098978` without it).
- Fixed after the second review (human agent, 2026-12-22): a slope of whole turns in degrees or grads is the constant body; a body that is not linear goes brute before the int64 check; each polynomial coefficient sums on its own (`\sum_{n=1}^{10^{400}} (π*n+1)` was inf); a BigReal whole angle takes its fraction's trig in BigReal (digits past the 16th were wrong); `const_coeff` reads a whole literal past int64 (`1e20`).
- Every branch added here was removed alone and the tests run; each goes red without it.

### Task 10: Python, the display and the e2e rows

`CalcValue`, `format_result`'s `BigInt` path with its unit rows, and the golden assertion were done in Task 1; what is left is the e2e rows and the look in the app.

**Files:**
- Modify: `src/tcalc/ui/controller/utils.py:53` (`format_result`), `src/tcalc/core/utils.py:5` (`CalcValue`); `tests/py/e2e/test_eval_e2e.py` (the golden table and its assertion at `:1163`).
- Test: the existing `format_result` unit test file under `tests/py/unit/`.

**Interfaces:**
- Consumes: `calc_native.BigInt`, `calc_native.decimal_text`, `calc_native.integer_text` (Task 1).
- Produces: `format_result` gives `_group_digits(decimal_text(value, RESULT_DIGITS))` for a `BigInt` with `group=True`, the existing exact-value line, and `integer_text(value)` with `group=False`. `CalcValue` holds `calc_native.BigInt`. The golden assertion compares a `"BigInt"` row's whole text (`str(out) == expected_value`), not a part of it.

- [ ] **Step 1: Write the failing tests:**
  - Unit, with a fake `BigInt` class and fake `decimal_text` and `integer_text` patched by dotted path (`tests/py/unit/core` is the shape): `group=True` returns the grouped `decimal_text` text; `group=False` returns `integer_text`'s.
  - e2e: every row of the spec's *Cases* table and the RAD rows of *Next to the multiprecision mode*, as `param(expr, type, value, id=...)`, with the spec's exact value; a BigReal row keeps the golden table's part match, and `sin(1e20)` pins the first 50 digits of master's `sin(10^{20})` (`-0.64525128526578084420581171131252300740690419668689`). Two round-trip rows go in their own test function (a different setup): `format_result(_eval("100!"))` and `format_result(_eval("10^{20}"))` evaluated again give the same `str`.

- [ ] **Step 2: Run to see them fail**

Run: `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py -q` and the unit file.
Expected: FAIL on the `format_result` `BigInt` paths and the round trip; the value rows pass already from Tasks 2 to 9, which the report states.

- [ ] **Step 3: Implement `format_result` and `CalcValue`.**

- [ ] **Step 4: Run to see them pass, then `make typecheck` and `make py-lint`**

Expected: green, no mypy error.

- [ ] **Step 5: Show the diff,** then run the app (`python -m tcalc`) and look at `100!`, `2^{64}` and `1e20` in the result line, MR and history, in the flat and the math display mode and both themes, and say what was seen.

**As done (2026-12-22):** every row of the spec's *Cases* and the RAD rows of *Next to the multiprecision mode* has an e2e row; they passed with no code change (Tasks 1 to 9), and so did the round trip (`test_bigint_result_text_reads_back`), whose `format_result` path Task 1 wrote. `str` of a BigReal shows 16 digits, so the golden table cannot pin one: the BigReal rows went to `test_bigreal_exact_held_digits` (75 digits, exact) or `test_bigreal_close_results` (`100!/101`), `2^{64}+i` to `test_bigcomplex_exact_held_digits`, and `sin(1e20)` is a golden `BigReal` row (its type tells the BigInt read from a double's): no table pins 50 digits, and against python-flint TCalc's value is right to about the 63rd digit, short of `test_bigreal_close_results`' 1e-72. The `1e-1` golden row cannot tell a double from a Rational (the golden `float` branch takes both); #240's `ROOT_CASES` rows pin `1e-1` as a double. Review (Gemini): `2^{62}` was a second copy of `2^62` and went; the round trip checks the `BigInt` type both ways; `10^{5000}` and `1e5000` went to the held-digits table. Looked at: `scripts/probe shot` of `100!`, `2^{64}` and `1e20` in the light and the dark theme (result line `9.3326215443944152682e+157`, `18,446,744,073,709,551,616`, `1e+20`, as master shows `10^{20}`); MR, the history and the math display mode were not looked at in the app.

### Task 11: The probe operand

Done in Task 1 (human agent, 2026-12-21). Left: Step 3's run, `int 2`, once Task 3 lands.

**Files:**
- Modify: `src/native/tools/probe/frame.hpp:212`, `:299`; `docs/probe.md`.

**Interfaces:**
- Consumes: Task 1.
- Produces: `bigint:<digits>` as an operand kind of `scripts/native_probe`, read with `BigInt(text)`, and a `BigInt` result written with the type `BigInt`.

- [ ] **Step 1: Run it to see it refused**

Run: `make native-probe && scripts/native_probe apply mod bigint:18446744073709551616 int:7`
Expected: an unknown operand kind error.

- [ ] **Step 2: Add the kind and the result name, and the line in `docs/probe.md`.**

- [ ] **Step 3: Run it again**

Run: the same command.
Expected: `int 2` (`2^{64} mod 7`).

- [ ] **Step 4: Show the diff.**

**As done (2026-12-22):** `scripts/native_probe apply mod bigint:18446744073709551616 int:7` gives `int 2`.

### Task 12: Docs

**Files:**
- Modify: `docs/user-manual.md` (*50 digits*), `docs/glossary.md` (*Multiprecision*), `docs/architecture.md` (the value types and *Exact first, promote on demand*), `docs/superpowers/findings/big-integer.md`.

- [ ] **Step 1: Write the lines the spec's *Docs* section names,** in the files' own style, with no hard wrap.
- [ ] **Step 2: Record in the findings what Tasks 3 to 10 measured** (benchmarks, pins updated and why), each with its command.
- [ ] **Step 3: Show the diff.**

### Task 13: The dead code runs

**Files:**
- Read and run only: the candidates of the spec's *Dead code after the arm*.

- [ ] **Step 1: For each unreachable candidate,** put a throwaway throw in it (never committed), run `make native-build && make native-test` and the e2e files, and the inputs the spec names; then take the throw out.
- [ ] **Step 2: For each redundant reader,** turn the rule off (`nullopt`), run the same tests and the gcd, lcm, mod and trig benchmark groups against master; then put it back.
- [ ] **Step 3: Write the results in the findings** (command, output, date, commit) and report to the human agent which candidates the runs show dead. Nothing is removed in this task: each removal is asked first, and done as its own change.

**As done (2026-12-22):** the runs are in findings/big-integer.md (Task 13). No test reaches `held_literal`'s value or `exact_divisor`'s `BigInt` branch; `long_literal`, `whole_of`, `coerce`'s whole BigReal read and `require_integer`'s BigReal path are reached; the rule's exact read stays (a fraction divisor needs it, and gcd, lcm and mod run 3 to 4 times slower without it). Removed after the human agent's approval (2026-12-23), as its own change: `held_literal`, `exact_divisor`'s `BigInt` branch, and `long_literal` and `short_number`, which had no job left; cases for the inputs they read were pinned first.

## After the plan

- The GitHub edit that takes the decided rows out of #275's mode on list is written as a before and after, shown to the human agent, and made only on approval.
- The milestone (22 proposed) and the branch are the human agent's.

## For the pull request

What the PR description names, from the spec's decisions and the tasks' notes; each decision credited to the human agent with its date.

- Closes #352, and #322: every row of #322 (an int64 past $2^{53}$ in a list or an int64 mean) gives its exact value.
- Closes too, every row of each run on master ed970c5 and on the branch (2026-12-23): #299 (sin, cos, tan of an int64 past $2^{53}$), #323 (a list of a complex beside a BigReal or an int64 past $2^{53}$), #334 (a closed trig sum's frequency past a double), #359 (a brute loop that ends at int64's largest value). In part: #337, whose `(-2)^{10^{20}+1}` is still `inf` where `-inf` is expected.
- The whole branch review (2026-12-23) found three regressions, fixed in 455b250, f447148 and 41ecfed; the cleanups are 6e5ff57 and 864d757. What stays brute and what was dropped is in the findings.
- Decisions (human agent):
  - the `BigInt` arm and its bound, `kMaxIntBits` (2026-12-21);
  - the $2^{53}$ rule for trig and rounding, `sin(4611686018427387905)` (2026-12-21);
  - #240 kept for a scalar, lists and int64 reductions fixed (2026-12-21);
  - a whole dotted literal past int64 is a `BigInt` (2026-12-21);
  - rows that used a big literal as a double take its exact type (2026-12-22);
  - no branch without a red test (2026-12-22);
  - one source for the bound (2026-12-22);
  - the factorial product tree in this work (2026-12-22).
  - Σ and Π limits past int64: closed forms take the `BigInt` and stay exact, a brute body counts in `BigInt`, a sampled trig slope past int64 is #275's mode, the product guards keep master's message (2026-12-21, 2026-12-22).
- Bugs fixed on the way, each with its test:
  - `sin(2^{62}+1)` read a rounded double (Task 3's promotion);
  - `0⌄(-2)` gave `nan`;
  - `nCr(2^{62}+1,1)` and `nCr(3+1,2)` were `integers only` errors;
  - `past_int_bound` built a 16385-bit bound on every call (`25!` +47% against master);
  - the factorial loop (`1754!` +122% against master).
- Measured against master (Release): faster for `170!` to `1754!`, `2^{64}`, `mod(2^{64},7)`; accepted slower: `100!` +21%, `3400!` +79%, the `1e20` literal (an exact integer against a double), and the closed trig sums, which read each angle exactly (`\sum_{n=1}^{100} sin(n)` 1.01 to 1.96 µs, `\sum_{n=1}^{100} sin(n/3)` 2.73 to 5.30 µs); measured too: `1e5000` to `1e5461` build `10^power` before master's BigReal takes them (15 to 17 µs against 0.13 to 0.16 µs). Numbers are in findings/big-integer.md.
- Opened on the way: #357 and #358 (the Rational side), #359 (a brute loop at int64's largest value; the `BigInt` counter ends it), #360 (a geometric sum's `inf - inf` nan), #361 (a closed trig sum reads a constant symbolic argument as a double), #362 (a periodic trig sum with an inexact phase multiplies a rounding residue), #363 (a whole limit past the bound is refused as not whole).
- Kept: the exact mod rule stays (Task 13: a fraction divisor needs it, and gcd, lcm and mod are 3 to 4 times slower without it), so `mod(100!,7)` is `BigReal 0` where `mod(100!*7+3,7)` is `int 3`.
- Left for later: `(2^{64})^{1/2}` is a `Rational`, as `(8)^{1/3}`; #357 and #358 take the Rational side.
