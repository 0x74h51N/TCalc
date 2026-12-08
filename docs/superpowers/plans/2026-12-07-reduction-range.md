# Reductions past int64 and past double's range Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A reduction over Int64 values past int64, or over doubles past double's range, gives the right answer instead of a wrapped, nan, inf or zero one; a closed-form iterated op past int64 gives the exact BigReal brute force gives.

**Architecture:** The Int64 sum and variance are fixed in their kernels (`calc/statistic.cpp`), since a wrapped total is invisible after them. The double side runs again in its kernel too (Task 5: `apply` was tried first and rejected), on the column lifted to BigReal or BigComplex; a point's parts come through `reduce_points` column by column. A collection lifts a double the way a scalar op does (`to_big`), and a closed form past int64 returns `cpp_rat_to_big`.

**Tech Stack:** C++23 native core (Boost.Multiprecision `cpp_int`, `cpp_dec_float_50`), pybind11 binding, pytest e2e.

**Spec:** `docs/superpowers/specs/2026-12-07-reduction-range-design.md`

## Global Constraints

- Branch `fix/reduction-range`, worktree `.claude/worktrees/fix+reduction-range`, base master 79d182a. Issues #253 and #242, milestone 22.
- The worktree has no `.venv`: with `V` the `bin` of the main checkout's `.venv`, build with `make native-build PY=$V/python PYTHON=$V/python CLANG_FORMAT=$V/clang-format`, run Python tests with `PYTHONPATH=src $V/python -m pytest FILE -k IDS`, probes with `PYTHONPATH=src:scripts $V/python -m probes layers ...`, native tests with `src/native/build/native/native_tests --case ID`.
- A bug gets its test first: each test commit is red before its fix commit and green after. Each test and each fix is its own commit, `type/scope: what` in lower case, short bullet body, ending with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No commit before the human agent has seen the diff and said so; `make cpp-format` and `make py-lint-fix` before each commit (with the same `PY`/`PYTHON`/`CLANG_FORMAT` overrides). Never run clang-tidy.
- Operation cases are written without LaTeX; only the iterated `\sum` and `\prod` are LaTeX, as they have no other form.
- No magic numbers in native code: a new numeric literal is a named `constexpr` with a one-line why.
- The docs (findings entry) are the last commit.

## Review Focus

- A list of doubles whose result is an ordinary 0 (`mean(1,-1)`, `var(1.5,1.5,1.5)`, `min(0,1.5)`, `median(-0.5,0.5)`, `mean((1,1),(-1,1))`): stays the double 0 and is not run again in BigReal; Task 5 pins the value, the 1M benchmark the cost.
- A zero that is an underflow (`mean(5e-324,0)`, `median(5e-324,0)`, `mean(5e-324i,0)`, `var(1e-200,-1e-200)`): the kernel answers it wide; Task 5 pins it.
- An item that is the answer (`min(5e-324,1)`): the float, as on master; Task 5 pins it.
- A complex column past the range (`sum(1e308i,1e308i)`): BigComplex, not nan; Task 5 pins it.
- A mixed list where only the double part overflows (`sum(1e308,1e308,9223372036854775807)`): BigReal 2e+308; Task 5 pins it.
- An Int64 point list whose variance lands on two arms: the double part keeps its shortest decimal; Task 2 and Task 3 pin it.
- An Int64 mean or median past $2^{53}$: unchanged, the double (#322); Task 1 pins it as a guard.


### Task 1: Guards and the benchmark inputs

The guards are green on master and must stay green; the benchmark inputs let the last task measure the branch against master with one benchmark file.

**Files:**
- Modify: `tests/py/e2e/test_eval_e2e.py` (new `test_reduction_result_text` after `test_bigreal_kept_off_the_integer`; golden rows)
- Modify: `tests/benchmark/expressions.py` (beside `make_scalar_collection_expr`, `:468`)
- Modify: `tests/benchmark/perf/test_collection_pipeline.py:105-160`

**Interfaces:**
- Produces: `test_reduction_result_text(expr: str, written: str)`, asserting `format_result(_eval(expr)) == written` (`tcalc.ui.controller.utils.format_result`, default `group=False`). A new test because the golden table compares a collection's items with `==`, which a BigReal item has no overload for, and it cannot see a double's last digit; one line of why above it.
- Produces: `make_int_collection_expr(n: int) -> str` (`"[0,1,...,n-1]"`, the Int64 arm) and `make_zero_mean_collection_expr(n: int) -> str` (`n` doubles in `±(i+0.5)` pairs, whose sum is exactly 0) in `expressions.py`.

- [ ] **Step 1: Add the guard rows**

`test_reduction_result_text` rows (`expr`, `written`), ids `reduction-guard-*`:
`mean(1,2)` `1.5`; `mean(1,2,4)` `2.3333333333333335`; `median(1,2)` `1.5`; `median(9007199254740993,9007199254740995,1)` `9007199254740993`; `mean(9007199254740993,9007199254740993)` `9.007199254740992e+15`; `median(9223372036854775807,9223372036854775805)` `9.223372036854776e+18`; `var(1,2,3)` `1`; `mean(1,-1)` `0`; `sum(0.5,-0.5)` `0`; `mean((1,1),(-1,1))` `(0, 1)`; `max(1e308,1.7e308)` `1.7e+308`.
Golden rows (`expr`, type, value): `sum(1,2,3)` `int` `"6"`; `sum(9223372036854775807,1,-1)` `int` `"9223372036854775807"`; `\\sum_{n=1}^{3} 9007199254740993` `Rational` `"27021597764222979"`; `\\prod_{n=1}^{30} n` `BigReal` `"2.65252859812191"`.
If a row's text on master differs from the value above only in how it is written, take master's text and say so in the report; a different value stops the task.

- [ ] **Step 2: Run them, green on master's code**

Run: `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -k "reduction-guard or sum or prod" -q`
Expected: PASS.

- [ ] **Step 3: Add the benchmark inputs**

`AGG_OPS = ("mean", "median", "max", "sum", "var")`. Both aggregation tests take a third parameter `values` over `("decimal", "int", "zero-mean")`, mapping to `make_scalar_collection_expr`, `make_int_collection_expr`, `make_zero_mean_collection_expr`; the benchmark `name` stays `f"{op}-{name}"` for `decimal` (so it lines up with master's names) and is `f"{op}-{name}-{values}"` otherwise. `zero-mean` runs on the hot tiers only (`simple`, `medium`, `complex`): its second run is a BigReal pass, and the assign tiers reach 1,000,000 items. (Task 5 runs every input on every tier, once the zero was the kernel's.)

- [ ] **Step 4: Run the aggregation benchmarks once, quick**

Run: `PYTHONPATH=src $V/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -k aggregation -q --benchmark-disable`
Expected: PASS (each case runs once).

- [ ] **Step 5: Commit** (`test/eval: guards for reductions that already answer right` and `test/benchmark: aggregation over int and zero-mean lists, with sum and var`, two commits, after the human agent's approval)

### Task 2: A collection lifts a double by its shortest decimal

**Files:**
- Modify: `src/native/lib/collection/collection.cpp:79-101` (delete `double_to_bigreal`, `double_to_bigcomplex`, `complex_to_bigcomplex`; `promote_item` at `:139`, `:145` and its Complex branch call `to_big` / `to_big_complex` from `value.hpp`)
- Test: `src/native/tests/unit/test_collection.cpp` (beside `collection :: int promoted to big_real when mixed`, `:150`)
- Test: `tests/py/e2e/test_eval_e2e.py` (`test_reduction_result_text`)

**Interfaces:**
- Consumes: `tcalc::to_big(double)`, `tcalc::to_big_complex(double)`, `tcalc::to_big_complex(const Complex &)` (`value.hpp:204`, `:255`, `:244`).
- Produces: `promote_item(it, ScalarArm::BigReal)` on a double gives `to_big(d)`; Tasks 3 and 5 rely on it.

- [ ] **Step 1: Write the failing tests**

Native: `collection :: double joins big_real by its shortest decimal`: `Collection{K::List, {0.1, BigReal("1e400")}}`, item 0 equals `BigReal("0.1")`. The same for a complex: `Collection{K::List, {Complex(0.1, 0.2), BigComplex(...1e400...)}}`, item 0 equals `to_big_complex(Complex(0.1, 0.2))`'s parts `0.1` and `0.2`.
e2e rows in `test_reduction_result_text`: `[0.1,1e400]` `[0.1, 1e+400]` (id `list-double-beside-bigreal`); `(1e400,0.1)` `(1e+400, 0.1)` (id `point-double-beside-bigreal`).

- [ ] **Step 2: Run, red**

Run: `src/native/build/native/native_tests --case "collection :: double joins big_real by its shortest decimal"` and `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -k "double-beside-bigreal" -q`
Expected: FAIL, `0.10000000000000000555`.

- [ ] **Step 3: Commit the tests** (`test/collection: a double joining a BigReal keeps its shortest decimal`)

- [ ] **Step 4: Implement** in `collection.cpp` as listed under Files; include `value.hpp`. The Int64 and BigReal lifts stay.

- [ ] **Step 5: Build, run the two tests and the collection suites, green**

Run: the Step 2 commands, then `src/native/build/native/native_tests --case collection` and `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: PASS.

- [ ] **Step 6: Commit the fix** (`fix/collection: lift a double to BigReal by its shortest decimal`)

### Task 3: The Int64 sum and variance

**Files:**
- Modify: `src/native/lib/calc/statistic.cpp` (`sum_scalar` `:217-234`, `variance_scalar` `:236-270`, `stddev_scalar` `:272-280`, one helper in the anonymous namespace)
- Test: `src/native/tests/unit/test_statistic.cpp`
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Consumes: Task 2's `promote_item`.
- Produces: `BigReal big_of(__int128 total)` in `statistic.cpp`'s anonymous namespace, through `boost::multiprecision::cpp_int` (Task 5 replaced it with `BigReal(acc)`, which Boost builds exactly).

- [ ] **Step 1: Write the failing tests**

Native, one table in `test_statistic.cpp` (`struct Int64ReduceCase { const char *id; CollectionItem (Calculator::*fn)(const Collection &) const; std::vector<CollectionItem> items; const char *expected; }`, expected a BigReal text, compared exactly): `sum :: past int64 max` (`INT64_MAX`, `1`) `9223372036854775808`; `sum :: past int64 min` (`-INT64_MAX`, `-2`) `-9223372036854775809`; `var :: items past 2^53` (`9007199254740993`, `9007199254740995`) `2`; `varp :: items past 2^53` `1`; `var :: items near int64 max` (`INT64_MAX`, `INT64_MAX-2`) `2`.
e2e, `test_bigreal_exact_held_digits` (ids `sum-int64-*`, `var-int64-*`): `sum(9223372036854775807,1)` `9223372036854775808`; `sum(9223372036854775807,9223372036854775807)` `18446744073709551614`; `sum(-9223372036854775807,-2)` `-9223372036854775809`; `sum(-9223372036854775807,-9223372036854775807)` `-18446744073709551614`; `var(9007199254740993,9007199254740995)` `2`; `varp(9007199254740993,9007199254740995)` `1`; `var(9223372036854775807,9223372036854775805)` `2`.
e2e, `test_bigreal_close_results`: `std(9007199254740993,9007199254740995)`, exact `SQRT2_80` (a module constant, $\sqrt{2}$ at 80 digits from `scripts/probe ref "arb(2).sqrt()" --digits 80`).
e2e, `test_reduction_result_text`: `sum((9223372036854775807,1),(1,1))` `(9223372036854775808, 2)`; `varp((9007199254740993,1),(9007199254740995,2),(9007199254740997,2))` `(2.6666666666666666667, 0.2222222222222222)`.

- [ ] **Step 2: Run, red**

Run: `src/native/build/native/native_tests --case "sum :: past int64"` (and the `var` ids) and `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -k "int64 or varp" -q`
Expected: FAIL: `-9223372036854775808`, `8`, a `float` where a BigReal is asserted.

- [ ] **Step 3: Commit the tests** (`test/calc: an Int64 sum past int64 and a variance past 2^53`)

- [ ] **Step 4: Implement**

- `sum_scalar<std::int64_t>`: a total outside `[INT64_MIN, INT64_MAX]` returns `big_of(acc)`.
- `variance_scalar<std::int64_t, Sample>`: when any item fails `double_holds`, copy the column, `promote_item(it, ScalarArm::BigReal)` on each, and return `variance_scalar<BigReal, Sample>` of the copy. (Task 8 replaced it with an exact Int64 variance in double.)
- `stddev_scalar`: take the square root of whichever arm `variance_scalar` returned (`this->sqrt` for a BigReal, `std::sqrt` for a double), not by `T`.

- [ ] **Step 5: Build, run, green; then the statistic suites**

Run: the Step 2 commands, `src/native/build/native/native_tests --case statistic`, `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -q`
Expected: PASS, the Task 1 guards included.

- [ ] **Step 6: Commit the fix** (`fix/calc: an Int64 sum past int64 and a variance past 2^53 answer in BigReal`)

### Task 4: A closed form past int64 is a BigReal

**Files:**
- Modify: `src/native/lib/eval/closed_forms.cpp:140-149` (`value_from_big_rational`; `cpp_rat_to_big` at `:839` is declared before it)
- Modify: `src/native/tests/unit/test_eval.cpp:2178-2188` (the lattice row, in the fix commit)
- Test: `tests/py/e2e/test_eval_e2e.py`

- [ ] **Step 1: Write the failing tests**

`test_bigreal_exact_held_digits` (ids `closed-form-past-int64-*`): `\\sum_{n=1}^{2} 9223372036854775807` `18446744073709551614`; `\\prod_{n=1}^{2} 9223372036854775807` `85070591730234615847396907784232501249`; `\\prod_{n=1}^{2} 3037000500` `9223372037000250000`; `\\sum_{n=1}^{4294967296} n` `9223372039002259456`; `\\sum_{n=1}^{3} n*4611686018427387904` `27670116110564327424`; `\\prod_{n=1}^{3} 10^{20}*2^{n}` `64` followed by 60 zeros.
Golden: `\\sum_{n=1}^{5} 10^{20}*sin(nπ/2)` `BigReal` `"1e+20"` (the planned `\\sum_{n=1}^{4} 10^{20}*sin(n)` never reaches the conversion: a body that is not periodic runs in double, and its 1 ulp is #275).

- [ ] **Step 2: Run, red**

Run: `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -k "closed-form-past-int64 or sin" -q`
Expected: FAIL, `expected BigReal, got float`.

- [ ] **Step 3: Commit the tests** (`test/eval: a closed form past int64 is the BigReal brute force gives`)

- [ ] **Step 4: Implement**: past int64, `return Value{cpp_rat_to_big(r)};`, and the comment says the overflow lands where `+` and brute force put it. The lattice row in `test_eval.cpp` asserts a BigReal past int64, its comment the same.

- [ ] **Step 5: Build, run, green; then the closed-form suites**

Run: the Step 2 command, `src/native/build/native/native_tests --case "closed form"`, `--case closed_forms`
Expected: PASS.

- [ ] **Step 6: Commit the fix** (`fix/eval: a closed form past int64 returns a BigReal`)

### Task 5: A reduction past double's range runs again in its kernel

The rerun was first built in `apply` (`lift_items`, the Collection arms of `lift_to_big` and `lift_to_big_complex`, `widen_escaped` reading `Arm::Coll`, `ExactZero` on `reduce()`); the review of 2026-12-07 moved it into the kernels, where the column is (spec, Approaches). Every check below has a row that was red without it.

**Files:**
- Modify: `src/native/lib/calc/statistic.cpp` (new `lifted`, `escaped`, `rerun_wide`; `mean_pair`, `mean_scalar`, `sum_scalar`, `variance_scalar`, `stddev_scalar`'s comment)
- Modify: `tests/benchmark/expressions.py`, `tests/benchmark/perf/test_collection_pipeline.py` (the with-zero, constant and past-2-53 inputs, `min` in `AGG_OPS`, every input on every tier)
- Test: `src/native/tests/unit/test_eval.cpp` (two rows in `range_promotion_value_cases`)
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Consumes: Task 2's `promote_item`.
- Produces: a Point result needs no rule of its own: `reduce_points` runs the kernel on each column. Task 6 is covered here.

- [ ] **Step 1: Write the failing tests**

`test_bigreal_exact_held_digits` (ids `reduction-past-double-*`): `sum(1e308,1e308)` `2e308`; `sum(-1e308,-1e308)` `-2e308`; `sum(1e308,1e308,-1e308)` `1e308`; `sum(1.7976931348623157e308,1e292)` `1.7976931348623158e308`; `sum(1e308,1e308,9223372036854775807)` `2e308`; `mean(1e308,1e308)` `1e308`; `median(1.7e308,1.7e308)` `1.7e308`; `median(1e308,1.7e308)` `1.35e308`; `var(1e200,-1e200)` `2e400`; `varp(1e200,-1e200)` `1e400`; `var(1e-200,-1e-200)` `2e-400`; `mean(5e-324,0)` `2.5e-324`; `median(5e-324,0)` `2.5e-324`; the mean of nine `5e-324` and eleven `0` `2.25e-324`; `sum(1e-320,1e-320)` `2e-320`; `mean(1e-320,3e-320)` `2e-320`.
`test_bigreal_close_results`: `mean(1e308,1e308,-1e308)`, exact `str(Context(prec=100).divide(10**308, 3))`; `std(1e200,-1e200)`, `std(1e-200,-1e-200)` and `std(2e-162,-2e-162)`, exact `str(Context(prec=100).sqrt(Decimal("2e400")))`, `"2e-400"` and `"8e-324"`.
Golden `BigComplex`: `sum(1e308i,1e308i)` `"2e+308i"`; `sum(1e308+1e308i,1e308)` `"2e+308+1e+308i"`; `sum(1e-320i,1e-320i)` `"2e-320i"`; `mean(1e308i,1e308i)` `"1e+308i"`; `mean(2,5e-324i)` `"1+2.5"`; `mean(5e-324i,0)` `"2.5e-324i"`. Golden float `0.0`: `sum(1e308,1e308,-1e308,-1e308)`, `var(1e308,1e308)`, `std(1e308,1e308)`; complex `(0.0, 0.0)`: `mean(1e308i,1e308i,-1e308i,-1e308i)`.
`test_reduction_result_text`: `sum((1e308,1),(1e308,1))` `(2e+308, 2)`; `mean((1e308,1),(1e308,1))` `(1e+308, 1)`.
Guards in the golden table, by type: `min(5e-324,1)` float `5e-324`; `var(1.5,1.5,1.5)`, `var(1.9e-200,1.9e-200,1.9e-200)`, `min(0,1.5)`, `median(-0.5,0.5)` float `0.0`; Task 1's zero guards move there from `test_reduction_result_text` (`mean(1,-1)`, `sum(0.5,-0.5)`, `mean((1,1),(-1,1))` Point `(0.0, 1.0)`, `max(1e308,1.7e308)`), since the text cannot tell a float 0 from a BigReal one.
Native, in `range_promotion_value_cases`: `sum :: past double max widens` (`OpId::Sum`, a list of `1e308`, `1e308`) expected `BigReal("2e308")`; `mean :: zero stays double` (a list of `1.0`, `-1.0`) expected `Value{0.0}`.

- [ ] **Step 2: Run, red**

Run: `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py -q -k "reduction or point-past"` and the native ids.
Expected: FAIL, every row above but the guards (nan, inf, 0, a float where a BigReal is due).

- [ ] **Step 3: Commit the tests** (`test/eval: a reduction past double's range widens to BigReal`)

- [ ] **Step 4: Implement** (`statistic.cpp`)

- `lifted(items, target)` lifts a column item by item with `promote_item`.
- `escaped(result, total)`: `!std::isnormal(result) && total != 0`, per part for a complex.
- `rerun_wide<T>(items, reduce)` runs `reduce` on the column lifted to BigReal or BigComplex; a wide 0 returns `T{}`.
- `sum_scalar` and `mean_scalar` (double, Complex) call `rerun_wide` when `escaped(result, total)`; `mean_pair` (double) calls `mean_pair(to_big(a), to_big(b))`.
- `variance_scalar`'s double path: `spread` (an item unequal to the first) is set in the pass that squares the deviations; without it the variance is `0.0`; a variance that is not a normal double runs the BigReal variance on the lifted column.
- `sum_scalar`'s Int64 total past int64 is `BigReal(acc)`, straight from the `__int128`.

- [ ] **Step 5: Build, run, green; then the suites**

Run: the Step 2 commands, `src/native/build/native/native_tests`, `PYTHONPATH=src $V/python -m pytest tests/py/e2e/test_eval_e2e.py tests/py/e2e/test_reductions_e2e.py -q`
Expected: PASS, the guards included.

- [ ] **Step 6: Commit the fix** (`fix/calc: a reduction past double's range runs again in its kernel in BigReal`)

### Task 5b: The Int64 variance's 2^53 test rides in its first pass

Measured: the separate `any_of` pass of Task 3 cost `var` of 1,000,000 Int64 items 11.6 ms to 16.5 ms against master. No behavior changes, so no red test: the Task 3 rows stay green and the benchmark is the proof.

**Files:**
- Modify: `src/native/lib/calc/statistic.cpp` (`variance_scalar`)

Done in the same working tree as Task 5's fix; committed on its own.

- [ ] **Step 1: Implement**: the `any_of` goes; the lambda of the mean's pass sets `past_double` for an Int64 item `double_holds` rejects, and the BigReal variance runs after that pass when it is set.
- [ ] **Step 2: Run** the Task 3 native and e2e rows, then `var-*-int` and `var-*-past-2-53` in the aggregation benchmark against master. Expected: green; `sick-var-int` near master.
- [ ] **Step 3: Commit** (`perf/calc: the Int64 variance reads its 2^53 test in the mean's pass`)

### Task 6: A point result is read part by part

Covered by Task 5: `reduce_points` runs the kernel on each column, so `sum((1e308,1),(1e308,1))` and `mean((1e308,1),(1e308,1))` are rows of Task 5 and nothing in `apply` changes. No commit of its own.

### Task 7: Compare with master, then the findings

**Files:**
- Create: `docs/superpowers/findings/reduction-range.md`; Modify: `docs/superpowers/findings/README.md` (its line)

- [ ] **Step 1: Confirm the master build**

Master is built in Release from `git archive -o $CLAUDE_JOB_DIR/tmp/master.tar 79d182a`, unpacked in `$CLAUDE_JOB_DIR/tmp/master` (`make native-build NATIVE_BUILD_TYPE=Release` there), and the branch is built in Release too: the checkout's own builds are Debug, which says nothing about speed. Below, `MASTER_SRC=$CLAUDE_JOB_DIR/tmp/master/src`.

- [ ] **Step 2: Precision**

For each parametrized test of `test_eval_e2e.py` with an `expr` field (`test_native_eval_golden`, `test_bigreal_exact_results`, `test_bigreal_exact_held_digits`, `test_bigreal_close_results`, `test_reduction_result_text`), save one table per build:
`PYTHONPATH=src:scripts $V/python -m probes --src $MASTER_SRC layers --test tests/py/e2e/test_eval_e2e.py::TEST --field expr --only binding > $CLAUDE_JOB_DIR/tmp/old-TEST.txt`, the same without `--src` into `new-TEST.txt`, then `PYTHONPATH=src:scripts $V/python -m probes grade old-TEST.txt new-TEST.txt`.
Expected: every changed row is an input of the spec's Cases tables. Any other changed row is a regression: stop and report it with its two values.

- [ ] **Step 3: Performance**

Run the aggregation benchmarks on master's build and on the branch, the branch's benchmark file both times:
`PYTHONPATH=$MASTER_SRC $V/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -k aggregation -q -p no:cacheprovider --benchmark-json=$CLAUDE_JOB_DIR/tmp/bench-master.json` and the same with `PYTHONPATH=src` into `bench-branch.json`, then the medians side by side, worst ratio first.
Expected: every row but `var-*-past-2-53` within the noise band a row whose code did not change shows (`max`, x0.98 to x1.13 on 2026-12-07); `var-*-past-2-53` reported with its cost (x13 at 1M on 2026-12-07), which the human agent judges.

- [ ] **Step 4: Write the findings entry**: dated 2026-12-07, why a reduction did not widen (`reduce()` rows hold only `Coll`, nan is not out of range, a Point result was not read), the two lifts of a double (binary value against shortest decimal, `[0.1,1e400]`), and the Step 2 and Step 3 results with their commands.

- [ ] **Step 5: Commit** (`docs/superpowers: findings on reductions past the range`)

### Task 8: The whole-branch review's fixes

The review of 2026-12-07 (read-only, verified by probes on master and the branch) found two regressions of the branch and one answer wrong on master too. Each fix has rows red without it.

**Files:**
- Modify: `src/native/lib/calc/statistic.cpp` (`neumaier_add`, `neumaier_sum` over any real or complex part, the reruns of `sum_scalar` and `mean_scalar`, `variance_scalar<std::int64_t>`)
- Test: `src/native/tests/unit/test_statistic.cpp`, `src/native/tests/unit/test_collection.cpp`, `src/native/tests/unit/test_eval.cpp`, `tests/py/e2e/test_eval_e2e.py`

- [x] **Step 1: The failing tests**

The wide rerun keeps what the compensated double sum kept, `test_bigreal_exact_held_digits`: `sum(1,1e-308,-1)` `1e-308`; `sum(1e-308,1,-1,1e-308)` `2e-308`; `mean(1,1e-307,-1,0,0,0,0,0,0,0)` `1e-308`; `sum(1e200,1e308,1e308,-1e308,-1e308)` `1e200`. Golden: `sum(1e-320i,1i,-1i)` BigComplex `"1e-320i"`.
The Int64 variance is exact and a double, golden float: `var(9007199254740992,9007199254740991)` `0.5`, `varp(...)` `0.25`, `var(4503599627370496,4503599627370497)` `0.5`, `var(9007199254740993,9007199254740993)` `0.0`; the Task 3 rows past $2^{53}$ move from the BigReal tables to the golden float ones (`2.0`, `1.0`, `1.4142135623730951`, `2.0`), the point row to `(2.666666666666667, 0.2222222222222222)`. Native: a `DoubleReduceCase` table in `test_statistic.cpp` beside the BigReal one, which takes `sum :: past double max` and `sum :: a small term the wide rerun keeps`; the two reduction rows leave `range_promotion_value_cases` in `test_eval.cpp`.
The double lift to BigComplex (`collection :: double joins big_complex by its shortest decimal`), red with the binary lift put back for one run. Guards whose claim is the type move to the golden table (`mean(1,2)`, `median(1,2)`, `var(1,2,3)`, `median(9007199254740993,9007199254740995,1)`); the zero guards read the double arm (`mean(0.5,-0.5)`, `mean((0.5,1),(-0.5,1))`).

- [x] **Step 2: Implement**

- `neumaier_add<R>` is one compensated step for `double`, `BigReal` or a `BigComplex` part; `neumaier_sum<T>` reads a complex one part by part.
- The reruns of `sum_scalar` and `mean_scalar` sum the lifted column with `neumaier_sum<W>`; a list that is BigReal already keeps its plain sum (compensating it cost x4).
- `variance_scalar<std::int64_t>`: `S` in `__int128`, then the compensated sum of `double(n*x - S)^2` over $n^2 (n - 1)$; `past_double` and the BigReal arm for Int64 go.

- [x] **Step 3: Run**: native all but the two Release-only Pow stress cases; `test_eval_e2e.py`, `test_reductions_e2e.py`, `test_collection_bindings.py` 1189 passed; 1,000,000 items back to back, x0.86 to x1.14, `var` past $2^{53}$ x1.12 (was x13.9).
