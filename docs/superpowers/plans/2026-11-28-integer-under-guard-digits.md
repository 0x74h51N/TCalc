# A BigReal division that lands under its exact quotient Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A BigReal division whose quotient is exact in decimal gives that quotient, and the ops that read an integer from it (`fact`, `gamma`, `mod`, `intdiv`, gcd, lcm, nCr, nPr, the `\sum` and `\prod` bounds) read the right one (#288).

**Architecture:** A checked division in `calc/internal/helpers.hpp` takes Boost's quotient, rounds it to 62 digits and keeps the rounded one when Boost's own product gives the dividend back; `Calculator::div` and `trunc_div` call it. Two readers that refuse every BigReal (`require_integer`, and `coerce` for an Int64-only op) take a BigReal that is `whole` and within int64, through one helper, `calc_detail::whole_int64`.

**Tech Stack:** C++20, Boost.Multiprecision (`cpp_dec_float_50`), the native test runner, pytest.

**Spec:** `docs/superpowers/specs/2026-11-28-integer-under-guard-digits-design.md`

## Global Constraints

- No commit without the human agent's approval: every commit step stops, shows the files and the diff, and waits. Before it, `make cpp-format` and `make py-lint-fix`.
- Never run clang-tidy; the pre-push hook runs it.
- No magic number in native code: 62 is a named `constexpr`.
- `make native-build` after every C++ change; run the tests of what changed, not `make py-test`.
- Nothing is snapped: `whole` is the exact one; `snap_integer` and `snapped_whole` keep their callers and get no new one.
- No `WideReal` and no `cpp_int` in the division.
- The expected values are the spec's, from python-flint; a row's expected value is never read off TCalc's output.
- No em dash anywhere.

## Review Focus

- A negative operand or divisor: `(-3^{40})/3^{39}` and `3^{40}/(-3^{39})` are exactly `-3`; the rounding and the product check keep the sign.
- An exact quotient under 1 and over `10^{20}`: `(2*3^{39})/(4*3^{39})` is exactly `0.5`, `3^{80}/3^{40}` exactly `3^{40}`; the power of ten follows the quotient's order both ways.
- Operands near the held digits: `(10^{71}*3)/10^{71}` is exactly `3`, and `(3*10^{71}+1)/(10^{71})` keeps its `1e-71`.
- A dividend of 0 and a divisor of 0: `0/3^{40}` is `0`, `1/0` throws as today (`bigreal :: div zero throws`).
- Iterated sums whose body divides BigReals cost about twice what they cost today, no more: one brute `\sum` timed before and after in Task 1, Steps 6 and 10.

Each line has its row in the task that owns the code.

### Task 1: The checked division

**Files:**
- Modify: `src/native/lib/calc/internal/helpers.hpp` (beside `trunc_div`, which calls the new helper instead of `a / b`)
- Modify: `src/native/lib/calc/arithmetic.cpp:84-87` (`Calculator::div(const BigReal &, const BigReal &)` returns the helper's quotient)
- Test: `src/native/tests/unit/test_arithmetic.cpp`, `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Produces: `BigReal calc_detail::checked_div(const BigReal &a, const BigReal &b)` in `calc/internal/helpers.hpp`; `constexpr int kCheckedQuotientDigits = 62;` beside it, with a one-line why (Boost's quotient is good to about 64 digits, the finding of 2026-11-28 in `docs/superpowers/findings/combinatorics.md`).

- [ ] **Step 1: Native rows, red.** In `test_arithmetic.cpp`, a typed table `struct BigDivCase { const char *id; BigReal a; BigReal b; BigReal expected; };` and one loop with `test_detail::with_case(ctx, std::string("bigreal :: div ") + id, ...)` comparing `c.div(a, b) == expected` exactly. Rows (operands built from text, so no double sneaks in):
  - `exact integer`: `pow(BigReal(3), 40)`, `pow(BigReal(3), 39)`, `3`
  - `exact half`: `pow(BigReal(7), 30)`, `2 * pow(BigReal(7), 29)`, `3.5`
  - `exact under one`: `2 * pow(BigReal(3), 39)`, `4 * pow(BigReal(3), 39)`, `0.5`
  - `exact past int64`: `pow(BigReal(3), 80)`, `pow(BigReal(3), 40)`, `12157665459056928801`
  - `negative divisor`: `pow(BigReal(3), 40)`, `-pow(BigReal(3), 39)`, `-3`
  - `fraction past the promised digits`: `2e60 + 1`, `2`, `1000000000000000000000000000000000000000000000000000000000000.5`
  - `near the held digits`: `3e71`, `1e71`, `3`
  - `near the held digits, not whole`: `3e71 + 1`, `1e71`, `3.00000000000000000000000000000000000000000000000000000000000000000000001`
  - `zero dividend`: `0`, `pow(BigReal(3), 40)`, `0`
  - `inexact stays Boost's`: `1`, `7`, `BigReal(1) / BigReal(7)` (the helper changes nothing where the quotient is not short)
- [ ] **Step 2:** `make native-build && make native-test`. Expected: the five exact rows above `fraction past the promised digits` FAIL; `fraction past the promised digits`, both `near the held digits` rows, `zero dividend` and `inexact stays Boost's` PASS (`1/2` and `1/10^{71}` are exact inverses in Boost) and stay as guards.
- [ ] **Step 3: e2e rows, red.** A new test `test_bigreal_exact_held_digits(expr, expected)` beside `test_bigreal_exact_results` in `tests/py/e2e/test_eval_e2e.py`: the result is a BigReal and `Decimal(calc_native.decimal_text(out, 75)) == Decimal(expected)`. Its own test, not a stricter `test_bigreal_exact_results`: that comparison turns four of today's rows red that no division causes (`(1/3)^{40}*3^{40}`, `(1/922337203685477580)%*922337203685477580`, `(2*10^300)⌄3`, `(3*10^400)⌄7`; measured 2026-11-28). Rows, ids `div-exact-...`, every one a BigReal today (measured):
  - the spec's "An exact quotient, one division" and "An exact quotient, shown by ln or a power", with their Expected;
  - from "The ops that read an integer", every row whose Expected is an integer and whose op is `fact`, `gamma`, `mod` or `intdiv` (`(3^{40}/3^{39})!` `6`, `mod((-3^{40})/3^{39},3)` `0`...), and `mod(((3+10^{-60})*7)/7,1)` with `1e-60`, `((3+10^{-60})*7)/7` with `3.000000000000000000000000000000000000000000000000000000000001`.
- [ ] **Step 4: gcd and lcm rows, red.** To `test_native_eval_golden` (`tests/py/e2e/test_eval_e2e.py`), beside the gcd rows there, type `int`: `gcd(3^{40}/3^{39},6)` 3, `lcm(3^{40}/3^{39},4)` 12, `gcd(7^{30}/7^{29},21)` 7. `gcd-bigreal-just-under-integer` in `test_call_arg_errors` (`tests/py/e2e/test_reductions_e2e.py`) was `gcd(3^{40}/3^{39},6)`: that input is the first of these rows, and the id now names `gcd(3^{40}/(3^{39}+12),6)`. To `test_call_arg_errors`: `gcd((3^{40}+12)/3^{39},6)`, `gcd(3^{40}/(3^{39}+12),6)`, `only defined for integers`.
- [ ] **Step 5:** `PYTHONPATH=src python -m pytest tests/py/e2e/test_eval_e2e.py tests/py/e2e/test_reductions_e2e.py -q`. Expected: the new value rows FAIL except `2^{70}/2^{69}`, `10^{60}/10^{59}`, their ln and power rows, and `intdiv(6,3^{40}/3^{39})`; the error rows PASS.
- [ ] **Step 6: Cost before.** Release build (`make native-build NATIVE_BUILD_TYPE=Release`): time `Calculator::div` on an exact pair (`3^{40}`, `3^{39}`) and an inexact one (`1`, `7`), 20000 calls, best of 5, in a scratch C++ program linked against the native library, and `\sum_{n=1}^{2000} 3^{40}/(3^{39}+n)` through `evaluate_branch`, best of 5. Keep the numbers for Step 10.
- [ ] **Step 7: Implement `checked_div`.** `q = a / b`; when `q` is 0, infinite or nan, return it. Otherwise `c` is `q` rounded to `kCheckedQuotientDigits` significant digits: multiply by the power of ten that puts the last kept digit at the units (from `q.backend().order()`), `round`, multiply by the inverse power of ten (both powers built exactly, from text `"1e<n>"`, never by a division). Return `c` when `c != q && c * b == a`, else `q`. `require_nonzero(b)` stays in `Calculator::div`.
- [ ] **Step 8:** `make native-build && make native-test`, then the Step 5 command. Expected: all PASS.
- [ ] **Step 9: Guard rows.** A new test `test_bigreal_kept_off_the_integer(expr, shown)` beside `test_bigreal_close_results`: the result is a BigReal, `decimal_text(out, 75)` is not an integer, and `format_result(out)` equals `shown`, FLINT's value at the 20 digits the result line shows, exactly. Not a relative distance: the op after the division adds its own error (`ln` near 1 up to `8e-49`, gamma and factorial `5e-52`, measured 2026-11-28), and the result line is what the user reads. `7^{30}/(7^{29}-12)` shows `7`, which is its value at 20 digits; the held-digits check keeps it off the integer. Rows: the spec's "Near an integer and not one, one division" except `((3+10^{-60})*7)/7` (Step 3 has it), `shown` from FLINT at 20 digits; `ln((3^{40}/(3^{39}+12))/3)`, `ln((7^{30}/(7^{29}-12))/7)`, `((3^{40}/(3^{39}+12))/3)^{10^{18}}`, `(3^{40}/(3^{39}-12))!`, `((3^{40}+12)/3^{39})!`, `gamma(3^{40}/(3^{39}+12))`, `mod((3^{40}+12)/3^{39},3)`, `mod(3^{40}/(3^{39}+12),3)`, `mod((2*10^{60}+1)/2,1)`; `intdiv(3^{40}/(3^{39}+12),1)` 2 and `intdiv((3^{40}+12)/3^{39},1)` 3 go to `test_bigreal_exact_held_digits`. All PASS.
- [ ] **Step 10: Cost after.** Step 6 again on the fix. Write before and after into the findings entry of 2026-11-28.
- [ ] **Step 11: Commit**, after approval: `fix/calc: a BigReal division gives its exact quotient when Boost's product confirms it`.

### Task 2: nCr, nPr and the iterated bounds take a whole BigReal

**Files:**
- Modify: `src/native/lib/eval/eval.cpp:849-854` (`require_integer`)
- Modify: `src/native/lib/eval/eval.cpp` (`coerce`, before the block that turns a BigReal into a double)
- Test: `src/native/tests/unit/test_eval.cpp`, `tests/py/e2e/test_reductions_e2e.py`, `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Consumes: `calc_detail::whole(const BigReal &)` (exact, `calc/internal/helpers.hpp`).
- Produces: `std::optional<std::int64_t> calc_detail::whole_int64(const BigReal &)` beside `whole`: the integer when the BigReal is `whole` and within int64, else `nullopt`. No helper did this (`whole` is a bool, `narrow` and `literal.cpp` read int256 and cpp_int, gcd's `whole_operand` throws with gcd's name).

- [ ] **Step 1: Rows, red.** nCr and nPr rows of the spec to `test_fixed_arity_calls` (`nCr(3^{40}/3^{39},2)` 3, `nPr(3^{40}/3^{39},2)` 6) and `test_fixed_arity_errors` (`nCr(3^{40}/(3^{39}-12),2)`, `choose is only defined for integers`); the `\sum` and `\prod` rows to `test_native_eval_golden`, type `Rational` (6, 6, 12), the type `\sum_{n=1}^{3} n` has today and the error row `\sum_{n=1}^{3^{40}/(3^{39}+12)} n` to the native `iterated_msg_cases` in `test_eval.cpp` (`Sum limits must be whole numbers.`), together with a whole BigReal past int64, `\sum_{n=1}^{10^{19}} n`, which keeps today's message.
- [ ] **Step 2:** Run them. Expected: the nCr, nPr, `\sum` and `\prod` value rows FAIL; the error rows PASS.
- [ ] **Step 3: Implement.** `require_integer`: a BigReal that `whole_int64` reads is that integer; any other value keeps today's throw. `coerce`: for an op whose arms are exactly `arm_bit(Arm::Int64)`, a BigReal operand that `whole_int64` reads becomes `Value{std::int64_t}` before the BigReal-to-double demotion; any other BigReal goes on as today.
- [ ] **Step 4:** `make native-build && make native-test` and the two e2e files. Expected: all PASS.
- [ ] **Step 5: Commit**, after approval: `fix/eval: nCr, nPr and the sum and product bounds read a whole BigReal`.

### Task 3: The rows with no division, the spec and the app

**Files:**
- Modify: `docs/superpowers/specs/2026-11-28-integer-under-guard-digits-design.md` (an After column), `docs/superpowers/findings/combinatorics.md`

- [ ] **Step 1:** Run the spec's "The same value with no division" rows on the fix. Report them to the human agent with their values; no code for them in this branch.
- [ ] **Step 2:** Run every case of the spec through `tokenize`, `evaluate_branch` and `format_result` on the fix and add an After column; any row whose After is not its Expected is reported.
- [ ] **Step 3:** `make native-test`, `test_eval_e2e.py`, `test_reductions_e2e.py` and `ui/test_format_result_e2e.py`; `make py-smoke`.
- [ ] **Step 4:** Look at `(3^{40}/3^{39})!`, `mod(3^{40}/3^{39},3)` and `3^{40}/(3^{39}-12)` in the app with `scripts/probe shot`, written with `/` and with `\frac`.
- [ ] **Step 5: Commit** the docs, after approval: `docs/superpowers: integer under guard digits spec, plan and finding`.

### Done after the plan

Ordered by the human agent after the tasks and the branch review; each with its rows red first.

- A fraction beside a BigReal in a product or a quotient divides once (`Trait::ExactFraction`, `exact_product`, `exact_quotient`), and every integer reader snaps at 62 digits; the 50-digit snap had taken `10^{60}+1/2` for an integer (eddf38c).
- A BigReal product snaps at 62 digits, so `ln(((1/3)^{40}*3^{41})/3)` is `0` (78a12c0).
- A BigReal base under an exact `p/q` takes its `q`-th root first (be41fd4).
- Review cleanups (06047ce) and `scalbn` in place of powers of ten from text (6f3de90).

