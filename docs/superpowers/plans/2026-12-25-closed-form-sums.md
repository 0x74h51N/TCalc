# Closed forms: repeated decisions out, wrong answers fixed, Implementation Plan

**Goal:** `classify_walk` stays and stops doing `normalize`'s and the evaluator's work again, and the sums that give a wrong value, type or error give the loop's.

**Architecture:** No new layer and no second reader. One fact, which token takes the next one, gets a name and is asked in two places. Nested rows come from `rpn_of`, which keeps them. The value fixes are in the functions that make the values.

**Spec:** [2026-12-25-closed-form-sums-design.md](../specs/2026-12-25-closed-form-sums-design.md)

## Global Constraints

- The rules in `docs/rules/ai/` hold for every task.
- Changes in the main worktree. No commit without the human agent's approval of its diff.
- No second copy, and no function that does the job of an existing one in other code. There is no limit on lines.
- No sum is slower than on master by more than 20 us, inner sums included. Each task is measured against master before its diff is shown, and a slower row is the first sentence of the report.
- A body that closes on master still closes.
- No function or variable is moved or renamed, except what a task names.
- No check without a row that goes red when it is taken out.
- Each task's commit takes its own rows from the tests in the tree. The pre-push hook runs the tree as it is, so nothing is pushed while a row is red in it.

**The suites:**

```bash
make native-build && make native-test
PYTHONPATH=src python -m pytest -q tests/py/e2e/test_eval_e2e.py
```

### Task 1: classify_walk stops repeating normalize and the evaluator

**Files:** Modify `src/native/lib/eval/eval.cpp` (`ends_operand`, `iterate`), `src/native/lib/eval/internal/helpers.hpp`, `src/native/lib/eval/closed_forms.cpp` (`classify_walk`, `paren_element`, `affine_pow`). Test: `test_eval_e2e.py`.

**Interfaces:**
- Produces: `bool takes_next_term(const parser::Token &t)` in `internal/helpers.hpp`, in place of the declaration of `ends_operand`, which stays in `eval.cpp` for `normalize`. New function; the closest code is the first branch of `ends_operand`, which cannot be asked alone.

- [x] **Step 1: Add the missing rows.** To the golden table beside `closed-sum-unclosed-call`:

| Input | Expected | id |
| --- | --- | --- |
| \sum_{n=1}^{3} sin(n*√(2 | 0.4041554338768442 | closed-trig-unclosed-root |
| \sum_{n=1}^{3} n*√(2)) | 8.485281374238571 | closed-sum-stray-close-after-a-constant |
| \prod_{n=1}^{3} n*ln(2 | 1.9981479119335765 | closed-prod-unclosed-call |
| \prod_{n=1}^{3} ln(2)) | 0.33302465198892944 | closed-prod-stray-close |

- [x] **Step 2: Run the end to end suite.** Expected red: these four and the eight rows of "unclosed bracket", "stray close" and "first error" in the spec.
- [x] **Step 3: `takes_next_term`.** True for a sum or product and for a logarithm with a base. `ends_operand` returns its opposite for a Latex token. `classify_walk` takes two tokens where it is true and one everywhere else.
- [x] **Step 4: Brackets and literals.** `classify_walk` skips a bracket with no open side, and reads no number or constant when `look` is set. `paren_element` no longer asks about the open side.
- [x] **Step 5: Rows.** `classify_walk` calls `rpn_of` for a nested row. In `iterate` the tables are made before the closed form is tried, a loop inside another uses the outer one's, and the scope with no tables goes.
- [x] **Step 6: `affine_pow`.** Its two equal throws become one condition.
- [x] **Step 7: Run the suites.** Expected: the twelve rows are green, nothing else changes. Take each change out by itself and see its row:

| Change | Red without it |
| --- | --- |
| the length from takes_next_term | iterated-sum-closed-inner-sums-paren-args |
| a bracket with no open side is skipped | closed-sum-stray-close |
| no literal is read with look | closed-sum-first-error-in-a-call |
| rpn_of and not shunting_yard | closed-form inner sums with a constant part each |

- [x] **Step 8: Measure** the nested sums of the spec's table against master, then show the diff. Message: `fix/eval: read a sum's body without repeating normalize`

### Task 2: Products past six symbols

**Files:** Modify `internal/scalar.hpp` (`scalar_mul`, `scalar_div`, `scalar_add`), `closed_forms.cpp` (`poly_mul`, `poly_div_exact`, `ct_mul`, `ct_div`). Test: `test_eval.cpp`.

**Interfaces:**
- Produces: `Scalar scalar_mul(...)` and `Scalar scalar_div(...)`, no longer optional; `Scalar scalar_by_value(ops::OpId id, const Scalar &a, const Scalar &b)`, the last lines of `scalar_add` given a name because three functions need them. `scalar_div`'s divisor is not zero, which its callers see to.

- [x] **Step 1: Change four rows:** `symbol_slot_overflow_cases` expects `closed_form_taken()` to be `true`. See them red with the two rows "more constants than a scalar's slots".
- [x] **Step 2: `scalar_mul` and `scalar_div`** go on by the value. The checks behind them go, and the scalar rows of `test_eval.cpp` lose their `.value()`.
- [x] **Step 3: Run the suites and measure.** Expected: the six rows of Step 1 are green, nothing else changes.
- [x] **Step 4: Show the diff.** Message: `refactor/eval: give a product past six symbols its value`

### Task 3: Values, types and hidden errors

**Files:** Modify `closed_forms.cpp` (`ct_geo`, `poly_div_exact`, `classify_walk`, `try_closed_form`, `Loop`, `geometric_sum`, `trig_at`, `trig_sum`). Test: `test_eval.cpp`, `test_eval_e2e.py`.

**Interfaces:**
- Produces, in `closed_forms.cpp` alone: `void require_angle_digits(const Value &angle, const BigInt &times)`, `int sign_at(const Poly &p, const BigInt &n)`, `std::vector<BigInt> sign_changes(const Poly &p, const BigInt &a, const BigInt &b)`, `bool hides_zero(const Poly &b, const Loop &loop)`, and `first`, `last`, `divides_by_zero`, `in_angle` in `Loop`. All are new. The file finds no root of a polynomial today, and neither does the calculator; Boost's root finders work on doubles and stop at the fourth degree.

- [x] **Step 1: Add the missing row** to `test_iterated_zero_divisor_raises`: `\prod_{n=1}^{3} ln(1)/(n-2)` as `prod-zero-double-over-a-zero-divisor`. See it red with the rows of the spec for a hidden division, a zero's type, `30^{n}`, the angle past $2^{53}$ and the small slope.
- [x] **Step 2: More rows.** In `constant_part_cases`, closing before and after, red for a check that takes too much:

| Input | id |
| --- | --- |
| sin(n^{2}/n^{2}*n) | a quotient by a power |
| sin((2*n-3)/(2*n-3)*n) | a divisor zero between two whole numbers |
| sin((n-√(10^{40}+1))/(n-√(10^{40}+1))*n) | a divisor with a BigReal root |
| sin((n^{3}+2*n^{2}-4*n)/(n^{2}+2*n-4)) | a divisor with no whole root |

In `angle_declines`, each with the loop's own error:

| Input | id |
| --- | --- |
| \sum_{n=1}^{3} sin((n-2)^{2}/(n-2)^{2}) | a divisor that touches zero |
| \sum_{n=0}^{9} sin((n^{3}-12*n^{2}+41*n-42)/(n^{3}-12*n^{2}+41*n-42)) | a cubic divisor |
| \sum_{n=1}^{3} sin((n-2)/(n-2)+u) | a zero divisor before an undefined variable |
| \sum_{n=1}^{3} sin((n-2)/(n-2)*tan(n)+u) | a zero divisor before a part with no term |

In `iterated_closed_budget_cases` `\sum_{n=1}^{100000000} ln(1)/n` is a double, id "a zero double over the variable, past the budget". This one is red on master for its type.

- [x] **Step 3: Zeros.** `ct_geo` and `poly_div_exact` return the zero they were given.
- [x] **Step 4: Divisors.** `sign_changes` gives the n of a range at which a polynomial takes another sign, the first n included: it asks itself about `p(n+1) - p(n)`, and halves each stretch between two of those. `hides_zero` looks for a zero among them. `classify_walk` asks it where it divides, after an exact division, in an angle or for an inexact zero, and notes the answer in the loop. `ct_div` stays as it is. `try_closed_form` raises the Math error when the body has a term. The argument of a sine is walked with a copy of `Loop` that has `in_angle` set.
- [x] **Step 5: Angles.** `require_angle_digits` replaces the int64 check of `trig_sum` and is asked for the phase in `trig_at`.
- [x] **Step 6: `geometric_sum`** adds its result to a Rational `0`.
- [x] **Step 7: Run the suites.** Expected: the rows of Steps 1 and 2 are green, nothing else changes. Take each check out by itself and see its row:

| Check | Red without it |
| --- | --- |
| the turns of the difference | a divisor that touches zero |
| the error is raised | a divisor that is no line |
| only when the body has a term | a zero divisor before a part with no term |
| in an angle | a line over itself from zero |
| an inexact zero in a body | sum-zero-double-over-a-zero-divisor |
| not for any other body | exact division fills the hole |
| the digits of a slope; at both ends of the range | closed-trig-double-slope-past-2-53; closed-trig-double-slope-from-below-minus-2-53 |
| the digits of a phase | closed-trig-double-phase-past-2-53 |
| for a double alone | trig-slope-past-double-digits |
| the zero of ct_geo | a zero double times a power |
| the Rational 0 of geometric_sum | whole powers whose last ratio step passes int64 |

Two are held by a time: a zero is searched only after an exact division (1 us less for an inner sum such as `sin((a+b)/(b+2))`), and `sign_at` reads a fraction's sign from the fraction (1.6 us less).

- [x] **Step 8: Measure and show the diff.** Message: `fix/eval: give a closed form the loop's zeros, types and errors`

### Task 4: The whole

- [x] **Step 1: Sweep** the 211120 sums against the loop: at most 58 with another value, each an angle past $2^{53}$.
- [x] **Step 2: Benchmark** against master: `python -m pytest tests/benchmark/perf/test_iterated_pipeline.py`.
- [x] **Step 3: The app.** Type `\sum_{n=1}^{3} n*ln(2`, `\sum_{n=1}^{1000} √(2)*n` and `\sum_{n=10^{16}}^{10^{16}+2} sin(√(2)*n)`: a value, a value at once, and "needs multiprecision mode" on the screen.
- [x] **Step 4: Report** the times first, then what is left red: the three rows of Task 5.

### Task 5: A constant is evaluated once

Last and by itself, after Task 4 is approved.

**Files:** Modify `eval.cpp` (`LoopTables`, `iterate`, `walk_rpn`, `rpn_of`), `internal/helpers.hpp`, `closed_forms.cpp` (`constant_part`, `classify_walk`). Test: `test_eval.cpp`, `test_eval_e2e.py`.

**Interfaces:**
- Produces: `Value eval_constant(std::span<const parser::Token> operand, const Calculator &, Calculator::AngleUnit)` in `internal/helpers.hpp`: `eval_rpn`, and the value is kept for the loop that runs. New, since nothing keeps a value today; `LoopTables` keeps rows only.

- [x] **Step 1: Rows.** The three "is evaluated once" are red, with a fourth, "a constant alone in a bracket is evaluated once". `loop-constant-under-a-percent` and `loop-constant-of-the-outer-variable` hold the values, with master's loop as the expected number.
- [x] **Step 2: On a copy first.** Keeping the tokens instead of the value was turned down there (spec, section 8).
- [x] **Step 3: Keep the value.** `constant_part` calls `eval_constant` for one operand. `walk_rpn` looks an operand up before it evaluates it. An inner loop has its own values and the outer loop's rows.
- [x] **Step 4: A token alone in a bracket** is classified where it stands, as `eval_element` reads it, so both know it by the same token.
- [x] **Step 5: Run the suites,** and take each check out:

| Check | Red without it |
| --- | --- |
| one operand is kept, not an op over constants | loop-constant-under-a-percent |
| each loop has its own values | loop-constant-of-the-outer-variable |
| a token alone in a bracket is read where it stands | a constant alone in a bracket is evaluated once |
| the term a sum takes is skipped with it | the three rows of Step 1 |

- [x] **Step 6: Measure.** Six nested sums: 0.31 ms, 16.9 on master. No row slower than master by more than 20 us for a sum.
- [ ] **Step 7: Commit**, after the diff is approved: `perf/eval: evaluate a sum's constant once`

Other docs are a separate piece of work after the code.
