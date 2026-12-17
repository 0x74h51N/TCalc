# Iterated Body Preparation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When an iterated op's body has no closed form, shunt each row of the body once per brute loop, filled by the walk itself, and measure the gain against `b4a2017`.

**Architecture:** `tokenize`, `parser::Token`, `try_closed_form` and the walk stay as they are. `iterate` runs `try_closed_form` with no tables (its `trig_arg_phi` walks a row it frees), and when it declines, arms its own `LoopTables` with an RAII `TablesScope` before the loop. The walk fills them on the first step: `rpn_of` (in `eval_row` and `trig_from_tokens`) stores each row's shunted copy keyed by its span; later steps read them. Nothing walks the body ahead of the loop ([finding](../findings/iterated-body-preparation.md)).

**Tech Stack:** C++20, GCC, `-Wall -Wextra -Wconversion -Wsign-conversion -Wold-style-cast`, Boost.Multiprecision, `native_probe`, pytest-benchmark.

**Spec:** `docs/superpowers/specs/2026-12-16-iterated-body-preparation-design.md`

## Global Constraints

- `tokenize`, `parser::Token`, `NumberToken`, `TokensBranch`, `try_closed_form` and `closed_forms.cpp`, the Python production code, the UI, the bindings and the `.pyi` stubs do not change.
- `VarStore` does not change (a non-goal of the spec): `std::string(1, ch)` (`eval.cpp:1052`) fits libstdc++'s small string buffer and `vars_[name] = v` on an existing key allocates nothing, so a `std::string_view` lookup has no allocation to remove.
- No new source or header file and no `CMakeLists.txt` change. `LoopTables`, `loop_tables` and `TablesScope` stay in `eval.cpp`'s anonymous namespace; only `rpn_of` is declared in `eval/internal/helpers.hpp`, because `exact.cpp` calls it.
- One walk: `walk_rpn`, `eval_elements`, `eval_element`, `eval_latex`, `latex_operands`, `eval_call`, `log_operands`, `eval_op` and `exact.cpp` are not copied, and nothing walks the body ahead of the loop. The tables are filled only by `rpn_of`.
- Every `if` and ternary the change adds has a test or a measurement, named in its step, that fails without it; no loop runs on a hit (human agent, 2026-12-16).
- The tables are off while `try_closed_form` runs: `trig_arg_phi` walks a row it frees (`closed_forms.cpp:329-344`), and with the tables on there `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin((m+1)/2)+\sum_{m=1}^{4} cos((m+2)/3))` gives `9.430513157357542` for `10.831215110853602` in `RAD`; the spike's literal table, not taken, also gave `19.900492509162724` for `16.173424387386035` on `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))`.
- A row is stored only after `shunting_yard` returns; nothing catches its exceptions.
- Every row of Task 2 keeps the value it has on `b4a2017`.
- No magic numbers past `0`, `1`, `2` and `100`; no pointer arithmetic in `src/native/lib/`.
- Baselines and spikes run in a detached worktree at `b4a2017` outside the repository (`git worktree add --detach <dir> b4a2017`), never in the working tree.
- No commit without showing the diff to the human agent and their approval; never run clang-tidy.

## Review Focus

- An invalid literal after an earlier error: `\sum_{n=1}^{3} (u + 1e99999999999999999999)` throws `undefined variable u`, not `Undefined` (Task 2 table).
- Closed-form inner sums inside a brute outer body, where `trig_arg_phi` walks a row it frees on every outer step: `16.173424387386035` and `10.831215110853602`, the two rows of the Global Constraints (Task 2, Task 3 Step 1).
- Nested and shadowed loops: an inner `iterate` takes its body's RPN from the outer tables, runs `try_closed_form` with no tables, arms its own tables for its loop, and the loop variable comes back after a throw (Task 2; the restore after a throw is the existing `iterated :: the loop variable is restored when the body throws`, `test_eval.cpp:2378`).
- Exact rules inside a brute loop read tokens, not values: `sin π`, `mod(10^{n+80}, 7)`, `log_{2}(2^{n})`, the root of `e` keep their exact values (Task 2).
- A row `exact.cpp` cuts out of a raw call argument is stored on first use like any other: `\sum_{n=1}^{3} mod((n+2)!, 7)` is `Rational(10)` (Task 2).

### Task 1: Measure the breakdown and the ceiling of the gain

The spec asks for the breakdown before the walk is written; the ceiling says how much of a brute step the preparation can take at most. The five literal bodies and five brute bodies hold no nested sum and nothing a closed form runs on inside the loop, so a lazy fill on them caches exactly the rows and literals the tables will hold, and its time is the ceiling.

**Builds on:** `run_tokens` and `add_time` (`src/native/tools/probe/main.cpp:106,482-500`), `docs/probe.md` (`tokens` line), the lazy-fill spike in `docs/superpowers/findings/iterated-body-preparation.md`, `ITERATED_LITERAL_EXPRESSIONS` and `ITERATED_SUM_BRUTE_EXPRESSIONS` (`tests/benchmark/expressions.py:81-102`).

**Files:**
- Modify: `src/native/tools/probe/main.cpp` (`run_tokens`)
- Modify: `docs/probe.md` (`tokens` line)
- Modify: `docs/superpowers/findings/iterated-body-preparation.md`

- [ ] **Step 1: Time `normalize` and `shunting_yard` in `native_probe tokens --time`**

In `run_tokens`, give the `normalize` and `shunting_yard` rows the same `add_time` the `tokenize` row has. In `docs/probe.md`, the `tokens` line says `--time` adds the median nanoseconds of `tokenize`, `normalize` and `shunting_yard` to their rows.

- [ ] **Step 2: Build Release and check the probe**

Run: `make native-build NATIVE_BUILD_TYPE=Release && make native-probe && scripts/native_probe tokens "0.5n" "(0.5n^{2}+1.5n)" --time 1000`
Expected: six rows, each with an `ns` value.

- [ ] **Step 3: Build the baseline worktree and the ceiling worktree, Release**

Baseline: a detached worktree at `b4a2017`. Ceiling: a second one at `b4a2017` with the lazy fill of the finding in `eval.cpp` (rows keyed in `eval_row`, literals keyed in `walk_rpn`'s `Number` arm, the inner `iterate` taking its RPN from the arena), without the per-hit check and with the containers Tasks 3 and 4 use (`std::unordered_map`, no stored text) in place of the spike's `std::map`s. In each: link `.venv`, then `make -C <dir> native-build NATIVE_BUILD_TYPE=Release && make -C <dir> native-probe`.

- [ ] **Step 4: Ceiling, one run after the other**

Run on the baseline, then on the ceiling: `<dir>/scripts/native_probe eval --no-closed-forms --unit rad --time 20` on the ten bodies of `ITERATED_LITERAL_EXPRESSIONS` and `ITERATED_SUM_BRUTE_EXPRESSIONS`.
Expected: one `ns` median per body and side; the ceiling's values equal the baseline's.

- [ ] **Step 5: The operand-stack pool on top of the ceiling**

In the ceiling worktree, keep the `std::vector<Value>` stacks of `walk_rpn` in a pool while the fill is armed (a stack taken at entry, cleared and given back after `eval_rpn` takes its result), rebuild Release, and rerun Step 4's command.
Expected: one `ns` median per body, beside Step 4's.

- [ ] **Step 6: Per-part breakdown in the branch's Release build**

Run:
- `scripts/native_probe tokens "0.5n" "0.5n^{2}+1.5n" "(2.5n+1.5)^{3}+0.25n" "3.14159n+1.5e-5" "2.71828n-2.5e3" --time 100000`
- `scripts/native_probe literal 0.5 1.5e-5 2.5e3 0.1234567890123456789012 --time 1000000`
- `scripts/native_probe apply ^ rat:628321/200000 rat:4/1 --time 100000` and `scripts/native_probe apply ^ rat:3/2 rat:3/1 --time 100000` (the `Rational` overflow retry against an in-range power)

- [ ] **Step 7: Record, restore Debug, and stop for the decision**

Record the commands and medians of Steps 4 to 6 in `iterated-body-preparation.md`, with the ceiling as a share of each body's brute time. Run `make native-build && make cpp-format`, and show the human agent the numbers and the diff. The human agent decides whether Tasks 3 and 4 go ahead and whether Task 5 runs.

### Task 2: The behavior rows, green on today's code

The preparation changes no value, so these rows go in green on `b4a2017` and stay green through Tasks 3 to 5. Every expected value below was read on `b4a2017` with `scripts/native_probe eval`.

**Builds on:** `UnitEvalCase` and `MsgCase` (`src/native/tests/unit/test_eval.cpp:61-118`), `iterated_msg_cases` and its loop (`test_eval.cpp:2318-2356`), the closed-forms switch as `test_eval.cpp:2808-2810` uses it, the `iterated :: the loop variable does not leak` case (`test_eval.cpp:2295`), and `test_native_eval_golden` (`tests/py/e2e/test_eval_e2e.py:1144`).

**Files:**
- Test: `src/native/tests/unit/test_eval.cpp`
- Test: `tests/py/e2e/test_eval_e2e.py`

- [ ] **Step 1: Three brute-loop tables, with closed forms off around them**

`iterated_brute_cases` (`UnitEvalCase`, ids `iterated brute :: ...`):

| input | unit | expected |
|---|---|---|
| \sum_{n=1}^{2} sin(90*n) | DEG | Value{Rational(1)} |
| \sum_{n=1}^{5} max(0.5n, 1.5) | RAD | Value{9.0} |
| \sum_{n=1}^{4} mean([0.5n, 1.5]) | RAD | Value{5.5} |
| \sum_{n=1}^{4} \sum_{m=1}^{3} (0.5n + 1.5m) | RAD | Value{Rational(51)} |
| \sum_{n=1}^{2} \sum_{n=1}^{3} (0.5n) | RAD | Value{Rational(6)} |
| \sum_{n=1}^{3} \sum_{m=5}^{2} (0.5n + m) | RAD | Value{Rational(0)} |
| \sum_{n=1}^{3} (n * sin(π)) | RAD | Value{Rational(0)} |
| \sum_{n=1}^{3} (n * sin π) | RAD | Value{Rational(0)} |
| \sum_{n=1}^{3} mod(10^{n+80}, 7) | RAD | Value{BigReal("15")} |
| \sum_{n=1}^{3} 10^{log(0.5n)} | RAD | Value{Rational(3)} |
| \sum_{n=1}^{3} log_{2}(2^{n}) | RAD | Value{Rational(6)} |
| \sum_{n=1}^{1} ((e)⌄(1/1000) - e^{1000}) | RAD | Value{BigReal("0")} |
| \sum_{n=1}^{3} mod((n+2)!, 7) | RAD | Value{Rational(10)} |

The message rows split by error kind, as the file's message loops each assert one kind (`ErrorKind::Invalid` at `test_eval.cpp:2356`, `ErrorKind::MathErr` at `test_eval.cpp:2373`).

`iterated_brute_invalid_cases` (`MsgCase`, message and `ErrorKind::Invalid`, as `iterated_msg_cases` is asserted):

| input | expected |
|---|---|
| \sum_{n=1}^{3} (1 + ()) | empty Point |
| \sum_{n=1}^{3} [0.5n, ] | empty element |
| \sum_{n=1}^{3} (u + 1e99999999999999999999) | undefined variable u |

`iterated_brute_math_cases` (`MsgCase`, message and `ErrorKind::MathErr`: `throw_math` raises the first, and `Math error` is `CalculatorError`'s default kind, `calc/internal/helpers.hpp:40`):

| input | expected |
|---|---|
| \sum_{n=1}^{3} (0.5n, 1.5) | unsupported operand type for add |
| \sum_{n=1}^{3} (0.5 / (n - 2)) | Math error |

`set_closed_forms_enabled(false)` before the three loops and `set_closed_forms_enabled(true)` after them.

- [ ] **Step 2: Two single cases, each with its own setup**

- `iterated brute :: a malformed body` (closed forms off, the only `ErrorKind::Malformed` row, `throw_malformed` at `eval.cpp:570`): `\sum_{n=1}^{3} (n +)` throws `Pop operand, not operand in stack.` with `ErrorKind::Malformed`.
- `iterated brute :: closed-form inner sums in a brute outer body` (closed forms on, the outer body has none): `eval_text(c, "\\sum_{n=1}^{3} (max(n,2)+\\sum_{m=1}^{4} sin(0.5m)+\\sum_{m=1}^{4} cos(1.5m))")` is `Value{16.173424387386035}`.

- [ ] **Step 3: Four e2e rows in the golden table**

In `test_native_eval_golden`'s table, beside the other `\sum` rows:
- `param("\\sum_{n=1}^{5} max(0.5n, 1.5)", "float", 9.0, id="iterated-sum-call-arg")`
- `param("\\sum_{n=1}^{4} mean([0.5n, 1.5])", "float", 5.5, id="iterated-sum-collection")`
- `param("\\sum_{n=1}^{3} 10^{log(0.5n)}", "Rational", "3", id="iterated-sum-exact-log")`
- `param("\\sum_{n=1}^{3} (max(n,2)+\\sum_{m=1}^{4} sin(0.5m)+\\sum_{m=1}^{4} cos(1.5m))", "float", 16.173424387386035, id="iterated-sum-closed-inner-sums")`

- [ ] **Step 4: Run them on today's code**

Run: `make native-build && make native-test` and `PYTHONPATH=src python -m pytest -q tests/py/e2e/test_eval_e2e.py`
Expected: everything passes, the new rows included.

- [ ] **Step 5: Commit, after the human agent has seen the diff and approved it**

### Task 3: Each row shunted once

The working tree holds the first build of this task, a preparation walk before the loop (`lower_start`, `PreparedBody`, `prepare_row`, `prepare_rpn`, `PreparedScope`). The human agent rejected it on 2026-12-16 because it does the walk's work a second time; this task takes it out and fills the rows from the walk itself.

**Builds on:** `eval_row` (`eval.cpp:1278-1283`), `trig_from_tokens` (`exact.cpp:655-669`), `iterate` and its `try_closed_form` call (`eval.cpp:921-978`, `945-949`), `DeadlineScope`'s shape (`src/native/lib/eval/deadline.cpp:43-53`), `boost::hash` (`<boost/container_hash/hash.hpp>`), `std::exchange`, Task 2's single cases and golden rows.

**Files:**
- Modify: `src/native/lib/eval/internal/helpers.hpp`
- Modify: `src/native/lib/eval/eval.cpp`
- Modify: `src/native/lib/eval/exact.cpp:665`
- Test: `src/native/tests/unit/test_eval.cpp`
- Test: `tests/py/e2e/test_eval_e2e.py`

**Interfaces:**
- Produces: `std::span<const parser::Token> rpn_of(std::span<const parser::Token> tokens, std::vector<parser::Token> &scratch)` in `helpers.hpp`: with no tables, `shunting_yard(tokens)` moved into `scratch`; else the stored row for `(tokens.data(), tokens.size())`, storing `shunting_yard(tokens)` the first time.
- Produces, in `eval.cpp`'s anonymous namespace: `using RowKey = std::pair<const Token *, std::size_t>;`, `struct LoopTables` with `std::unordered_map<RowKey, std::vector<Token>, boost::hash<RowKey>> rows`, `LoopTables *&loop_tables()` (a function-local `static` as `session_vars()` is, not `thread_local`, whose read in the module is a glibc call; `nullptr` outside a brute loop), and `class TablesScope` (explicit constructor from `LoopTables *` that stores `std::exchange(loop_tables(), tables)`, a destructor that puts the stored pointer back, non-copyable, non-movable).

- [ ] **Step 1: The row case, green before the change**

Beside Task 2's `closed-form inner sums in a brute outer body`, closed forms on: `iterated body :: closed-form inner sums with paren arguments`, `eval_text(c, "\\sum_{n=1}^{3} (\\sum_{m=1}^{4} sin((m+1)/2)+\\sum_{m=1}^{4} cos((m+2)/3))")` is `Value{10.831215110853602}`. In the golden table, beside `iterated-sum-closed-inner-sums`: `param("\\sum_{n=1}^{3} (\\sum_{m=1}^{4} sin((m+1)/2)+\\sum_{m=1}^{4} cos((m+2)/3))", "float", 10.831215110853602, id="iterated-sum-closed-inner-sums-paren-args")`.

Run: `make native-build && make native-test` and `PYTHONPATH=src python -m pytest -q tests/py/e2e/test_eval_e2e.py`
Expected: everything passes, the two new rows included.

- [ ] **Step 2: Take out the preparation walk**

From `eval.cpp`: `lower_start` (`peel_lower` back to its `b4a2017` body), `PreparedBody`, `prepared_body`, `prepare_row`, `prepare_rpn`, `PreparedScope` and its construction in `iterate`, and `<deque>`. `rpn_of`'s declaration and its callers in `iterate`, `eval_row` and `trig_from_tokens` stay.

- [ ] **Step 3: The tables, still on while `try_closed_form` runs**

Write `LoopTables`, `loop_tables` and `TablesScope`. `rpn_of` finds the stored row, or `emplace`s `shunting_yard(tokens)` after it returns. `iterate` builds `LoopTables tables;` and `const TablesScope on(&tables);` right after `try_closed_form` declines, before the loop.

Run: `make native-build && make native-test`
Expected: FAIL on `iterated body :: closed-form inner sums with paren arguments` only, with `9.430513157357542`: the outer loop's tables key `trig_arg_phi`'s freed rows.

- [ ] **Step 4: The tables off while `try_closed_form` runs**

`iterate` runs its `closed_forms_enabled()` and `try_closed_form` lines inside a block that opens with `const TablesScope off(nullptr);`, with a one-line comment naming `trig_arg_phi`.

Run: `make native-build && make native-test` and `PYTHONPATH=src python -m pytest -q tests/py/e2e/test_eval_e2e.py`
Expected: no build warning; everything passes.

- [ ] **Step 5: Format**

Run: `make cpp-format`

- [ ] **Step 6: Release regression against `b4a2017`, one run after the other**

Build Release on the branch. On the baseline worktree, then on the branch, `<dir>` being that side's tree.
1. `<dir>/scripts/native_probe eval --no-closed-forms --unit rad --time 20` on the ten bodies of Task 1, on `\sum_{n=1}^{200} \sum_{m=1}^{100} (0.5m^{2}+1.5n)`, `\sum_{n=1}^{2000} \sum_{m=1}^{10} (0.5m^{2}+1.5n)` and `\sum_{n=1}^{20000} \sum_{m=1}^{1} (0.5m^{2}+1.5n)`, and on `\sum_{n=1}^{20000} sin((n+1)/2)` and `\sum_{n=1}^{20000} (sin(0.5n+1.5)+cos(2.5n))`, in two rounds, the second in the reverse order.
2. `make -C <dir> py-benchmark PYTEST_ARGS="-k 'test_iterated_literal_eval_benchmark or test_iterated_literal_benchmark or test_iterated_brute_benchmark or test_iterated_closed_benchmark or test_calc_eval_benchmark' -p no:cacheprovider --benchmark-json=<side>.json"`, one normal run a side (human agent, 2026-12-16); `make -C` points `PYTHONPATH=src` at that tree's `src`, so the baseline side imports its own `calc_native`.

The JSON files go to a scratch directory outside the repository.
Expected: the same values on both sides; no iterated body or group slower than the baseline's spread; `Iterated Sum Closed` and `Calc Eval` within the baseline's spread.

- [ ] **Step 7: Record, restore Debug, show the diff, commit after approval**

Record the commands and medians in `iterated-body-preparation.md`. Run `make native-build && make native-test`.

### Task 4: Each literal read once: not taken

The human agent dropped this task on 2026-12-16. On top of Task 3 it adds a few percent on bodies with decimal literals, mostly inside the drift between single benchmark runs, and it costs a second table keyed by address on the path every number of a brute body takes: the table that gave `19.900492509162724` at a reused address ([finding](../findings/iterated-body-preparation.md)). `walk_rpn`'s `Number` arm keeps calling `literal_value`.

### Task 5: The operand-stack pool: not run

On top of the ceiling the pool moved the ten bodies by `-2.8%` to `+2.7%`, inside the baseline's own spread of `-0.1%` to `+2.8%` (Task 1 Step 5). With no proven gain it did not run, and the spec lists it as a non-goal.
