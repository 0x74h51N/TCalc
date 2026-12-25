# Iterated body preparation

## Lazy fill tried and rejected: it returns a wrong value (2026-12-16)

The idea: instead of walking the body tree before the brute loop, fill the tables on the loop's first step. While a scope is active, `eval_row` keys its shunted row by the span (`data`, `size`) it was given and stores it in an arena, and `walk_rpn`'s `Number` arm keys the literal's value by `&tok`; later steps read them back. It needs no second walk over the tree, because the real evaluator decides what is shunted and read.

It was built as a throwaway spike on `b4a2017` (`refactor/number-token-parts`) in `eval.cpp` only: the lazy tables in `iterate`, `eval_row` and `walk_rpn`, the inner `iterate` taking its `rpn` from the arena, and a check on every hit that the key still holds the tokens it was stored with.

### The run

```bash
scripts/native_probe eval '\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))' --unit rad
```

- `b4a2017`: `16.173424387386035`.
- Lazy spike: `19.900492509162724`, with 9 hits `STALE LIT now 1.5 cached 0.5`.
- The same row in `DEG` gave `19.23094442733269` on both.
- `make native-test` on the spike: 13428 passed. No test in the suite reaches this case.

### Why

The outer body has no closed form, so it runs brute; each inner sum has one (`trig_sum`). `trig_sum` calls `trig_arg_phi` (`closed_forms.cpp:334-344`), which shunts the argument into a local `rpn` and walks it with `eval_rpn`. The first inner sum's `rpn` (`0.5 m *`) is freed, the second's (`1.5 m *`) is allocated at the same address, and the lazy table, keyed by that address, hands back `0.5` for `1.5`.

Turning the tables off while `try_closed_form` runs gave `16.173424387386035` again and 13428 passed. Lazy fill is then right only while every row evaluated inside the scope lives as long as the scope, and nothing checks that; the suite did not see it break.

### What stays

Replaced on 2026-12-16: the lazy fill is right when the tables are off while `try_closed_form` runs, because `trig_arg_phi` is the only code that walks a row it frees (section "Fill on first use" below). The row above stays a correctness case.

## Breakdown and ceiling before the walk is written (2026-12-16)

Release builds of `b4a2017` (`refactor/number-token-parts`), each in a detached worktree. The ceiling is the lazy fill above without the per-hit check, its tables `std::unordered_map`s (a row keyed by its span's `data` and `size`, a literal by `&tok`) and the inner `iterate` taking its RPN from the arena. These ten bodies run no nested sum and no closed form inside the loop, so the lazy fill caches exactly what the preparation walk will, and its time is the most the preparation can take. The pool run adds a free list of `walk_rpn`'s operand stacks while the fill is armed.

```bash
B='\sum_{n=1}^{20000} '
<dir>/scripts/native_probe eval "${B}0.5n" "${B}(0.5n^{2}+1.5n)" "${B}((2.5n+1.5)^{3}+0.25n)" "${B}(3.14159n+1.5e-5)^{4}(2.71828n-2.5e3)^{4}" "${B}((3.14159n+1.5e-5)^{4}(2.71828n-0.1234567890123456789012)^{4})^{2}" "${B}n" "${B}n^{2}" "${B}(2n+1)^{3}" "${B}(n+1)^{4}(n-1)^{4}" "${B}(n+1)^{10}(n-1)^{10}" --no-closed-forms --unit rad --time 20
```

Medians in ms, one run of 20 per side, the baseline run twice to show its own spread; every side gives the same value on every body.

| Body | Baseline | Baseline again | Ceiling | Ceiling and pool |
|---|---|---|---|---|
| literal simple: 0.5n | 17.12 | 17.37 | 15.26 (-10.9%) | 15.12 (-11.7%) |
| literal medium: (0.5n^{2}+1.5n) | 41.29 | 42.05 | 34.83 (-15.7%) | 35.76 (-13.4%) |
| literal complex: ((2.5n+1.5)^{3}+0.25n) | 56.72 | 57.74 | 47.29 (-16.6%) | 46.18 (-18.6%) |
| literal heavy | 211.44 | 217.26 | 191.60 (-9.4%) | 188.45 (-10.9%) |
| literal sick | 207.37 | 211.78 | 157.43 (-24.1%) | 155.23 (-25.1%) |
| brute simple: n | 7.53 | 7.55 | 7.54 (+0.1%) | 7.43 (-1.3%) |
| brute medium: n^{2} | 13.67 | 13.96 | 13.06 (-4.5%) | 12.91 (-5.6%) |
| brute complex: (2n+1)^{3} | 33.68 | 33.96 | 28.79 (-14.5%) | 29.37 (-12.8%) |
| brute heavy: (n+1)^{4}(n-1)^{4} | 117.01 | 116.94 | 105.90 (-9.5%) | 102.99 (-12.0%) |
| brute sick: (n+1)^{10}(n-1)^{10} | 145.80 | 146.49 | 128.76 (-11.7%) | 126.03 (-13.6%) |

- The ceiling takes `9.4%` to `24.1%` off the literal bodies and up to `14.5%` off the brute bodies; `n` has no row and no literal to prepare.
- The pool against the ceiling alone is `-2.8%` to `+2.7%`, inside the baseline's own spread of `-0.1%` to `+2.8%`.

Per part, in the branch's Release build (`tokens --time` now times `normalize` and `shunting_yard` too):

```bash
scripts/native_probe tokens "0.5n" "0.5n^{2}+1.5n" "(2.5n+1.5)^{3}+0.25n" "3.14159n+1.5e-5" "2.71828n-2.5e3" --time 100000
scripts/native_probe literal 0.5 1.5e-5 2.5e3 0.1234567890123456789012 --time 1000000
scripts/native_probe apply ^ rat:628321/200000 rat:4/1 --time 100000
scripts/native_probe apply ^ rat:3/2 rat:3/1 --time 100000
```

- `shunting_yard` of one inner row, its `normalize` included: `84 ns` (`0.5n`), `115 ns` and `117 ns` (the two heavy rows), `200 ns` and `201 ns` (the complex and medium rows); `normalize` alone `50 ns` to `130 ns`.
- `literal_value`: `0.5` `46 ns`, `1.5e-5` `61 ns`, `2.5e3` `26 ns`, `0.1234567890123456789012` `628 ns`.
- `^` on two `Rational`s: `628321/200000` to the fourth (`3.14159n+1.5e-5` at $n = 1$, past the `int64` denominator, answered by the `BigReal` retry) `3173 ns`, against `170 ns` for `3/2` cubed. The heavy literal body has two fourth powers in each step, and a step takes `10.6 µs`.

## Rows shunted once (plan Task 3), against `b4a2017` (2026-12-16)

This is the preparation walk before the loop (spec approach B1), taken out on 2026-12-16 because it repeats `walk_rpn`'s arms; its numbers stay for comparison.

Release builds, the branch with Task 3 in the working tree against a detached worktree at `b4a2017`, one side after the other. Every body gives the same value on both.

The ten bodies, the command of the section above (medians in ms, baseline to branch, the ceiling beside): literal simple `18.15` to `16.27` (`-10.4%`, ceiling `15.26`), medium `43.88` to `36.72` (`-16.3%`), complex `62.77` to `48.86` (`-22.2%`), heavy `227.44` to `204.16` (`-10.2%`), sick `218.05` to `188.39` (`-13.6%`, ceiling `157.43`: its long literal is still read every step); brute `n` `7.86` to `7.93` (`+0.8%`, inside the baseline's spread), `n^{2}` `-5.8%`, `(2n+1)^{3}` `-15.6%`, heavy `-10.1%`, sick `-9.3%`.

```bash
PYTHONPATH=<dir>/src <dir>/.venv/bin/python -m pytest <dir>/tests/benchmark/perf/test_iterated_pipeline.py -k "test_iterated_literal_eval_benchmark or test_iterated_literal_benchmark or test_iterated_brute_benchmark or test_iterated_closed_benchmark" -q -p no:cacheprovider --benchmark-json=<side>_iterated.json
PYTHONPATH=<dir>/src <dir>/.venv/bin/python -m pytest <dir>/tests/benchmark/perf/test_calc_pipeline.py -k test_calc_eval_benchmark -q -p no:cacheprovider --benchmark-json=<side>_calc.json
```

- `Iterated Sum Literal Eval`: `-7.5%` (heavy) to `-16.6%` (complex); `Iterated Sum Literal`: `-7.9%` to `-16.9%`; `Iterated Sum Brute`: `-0.7%` (simple) to `-16.1%` (complex).
- `Iterated Sum Closed`: `-1.1%` to `+1.0%`, unchanged.
- `Calc Eval`, three runs a side: simple, medium and complex overlap (`1.11` to `1.24 µs` against `1.11` to `1.25 µs` on simple); heavy `243.9` to `249.0 µs` against `250.0` to `253.3 µs`, sick `346.3` to `353.5 µs` against `354.3` to `359.2 µs`.
- The same rows without the binding, alternating sides (`native_probe eval ... --unit rad --time 3000`, then `--time 20000`): heavy `248.1` to `251.1 µs` against `248.1` to `248.4 µs`, sick inside the baseline's spread, `2 + 3` `458` to `462 ns` against `469` to `472 ns`, `2 + 3 * 4 - 5` `1183` to `1197 ns` against `1193` to `1200 ns`. With `rpn_of` reading no thread-local (an experiment, put back), `2 + 3` was `457` to `459 ns` against `462` to `463 ns`: of the `10 ns` an `eval_row` outside a loop pays, about `6 ns` is the read of the prepared body's thread-local pointer (the null check the spec names) and about `4 ns` stays without it.

## Fill on first use, with the tables off while `try_closed_form` runs (2026-12-16)

Two throwaway spikes on `b4a2017` (with Task 2's test files copied in) fill the tables from the walk itself: rows in `eval_row` through `rpn_of`, literals in `walk_rpn`'s `Number` arm, each loop with its own tables.

With a content check on every hit (the row's tokens against a stored copy with `std::ranges::equal`, the literal's text against the stored text; `shunting_yard` or `literal_value` on a mismatch):

- `make native-test` 13448 passed, `test_eval_e2e.py` 1284 passed.
- Counters: 117 loops in the native tests and 12 in the e2e file, at most 7 rows stored, no mismatch. One body keeps 9 rows at 2000 and at 4000 outer steps.
- Mismatches appear only in inner closed-form sums: `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))` in `RAD` has 9 literal mismatches, `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin((m+1)/2)+\sum_{m=1}^{4} cos((m+2)/3))` in `RAD` has 6 row and 6 literal mismatches. Without the row check the second gives `9.430513157357542` for `10.831215110853602`.

With no check and the tables off while `try_closed_form` runs (`TablesScope(nullptr)` around it):

- `make native-test` 13448 passed, `test_eval_e2e.py` 1284 passed; the two rows above, `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin(0.5(m+1))+\sum_{m=1}^{4} cos(1.5(m+2)))` and `\sum_{n=1}^{3} (\sum_{m=1}^{4} sin(0.5(m+1)π)+\sum_{m=1}^{4} cos(1.5(m+2)π))` equal `b4a2017` in `RAD` and `DEG`.
- With the tables left on there: `19.900492509162724` for `16.173424387386035`, `9.430513157357542` for `10.831215110853602`, `4.08771986415634` for `10.594845256534573` (all `RAD`), and `13.052348905206903` for `12.289353777002688` (the `π` row, `DEG`).

`trig_arg_phi` (`closed_forms.cpp:329-344`) is the only code in `src/native/lib/eval/` that walks a row it frees: the other `shunting_yard` results in `closed_forms.cpp` go to `classify_walk`, which evaluates nothing, and `exact.cpp` builds no token vector. Since #364 `trig_arg_phi` is gone and `classify_walk` itself evaluates a body's constant part from such a row, so the tables stay off there for the same reason ([iterated-constant-part.md](iterated-constant-part.md)).

```bash
grep -n "shunting_yard(\|eval_rpn(\|eval_row(\|eval_element(" src/native/lib/eval/*.cpp
```

Timing, Release, `native_probe eval <bodies> --no-closed-forms --unit rad --time 20`, against `b4a2017`, two rounds in reverse order. B3 is the spike with the tables off, B1 the preparation walk (rows only, no literals):

| body | round 1, B3 | round 1, B1 | round 2, B3 | round 2, B1 |
|---|---|---|---|---|
| literal simple | -7.3% | -5.8% | -7.8% | -7.7% |
| literal medium | -13.7% | -10.5% | -15.0% | -11.6% |
| literal complex | -17.0% | -13.9% | -17.2% | -14.8% |
| literal heavy | -6.4% | -6.7% | -11.0% | -7.2% |
| literal sick | -20.6% | -11.6% | -22.4% | -9.9% |
| brute n | -0.1% | +1.5% | +0.7% | +2.0% |
| brute n^{2} | -2.3% | -0.3% | -7.9% | -6.6% |
| brute (2n+1)^{3} | -12.3% | -11.7% | -12.7% | -15.1% |
| brute heavy | -4.5% | -6.8% | -8.9% | -7.2% |
| brute sick | -6.5% | -7.5% | -8.2% | -8.9% |

The content-check spike measured within `1%` to `4%` of B1 on the brute bodies.

Nested loops, medians in ms over two rounds (`b4a2017`, B3, B1): `\sum_{n=1}^{200} \sum_{m=1}^{100} (0.5m^{2}+1.5n)` `39.97`, `40.47`; `33.72`, `35.83`; `36.50`, `36.98`. `\sum_{n=1}^{2000} \sum_{m=1}^{10} (0.5m^{2}+1.5n)` `41.25`, `43.83`; `35.97`, `38.17`; `37.59`, `36.68`. `\sum_{n=1}^{20000} \sum_{m=1}^{1} (0.5m^{2}+1.5n)` `57.13`, `60.40`; `59.14`, `61.53`; `47.91`, `48.00`: an inner loop of one step pays for its own tables on every outer step, while B1 shared the outer one.

`trig_from_tokens` through `rpn_of`, medians in ms over two runs (`b4a2017`, B3, B3 with `exact.cpp` as on `b4a2017`): `\sum_{n=1}^{20000} sin((n+1)/2)` `59.91`, `58.22`; `52.84`, `52.15`; `55.64`, `56.10`. `\sum_{n=1}^{20000} (sin(0.5n+1.5)+cos(2.5n))` `94.95`, `92.62`; `80.31`, `79.95`; `86.42`, `86.16`.

## Rows stored on the first step (plan Task 3), against `b4a2017` (2026-12-16)

Release builds: `b4a2017` in a detached worktree, and the working tree on `b4a2017` with Tasks 1 to 3 (row tables filled by `rpn_of`, off while `try_closed_form` runs; no literal table yet). Every body gives the same value on both sides.

The pytest groups ran once a side through `make py-benchmark`, baseline then branch (`<dir>` is that side's tree; `make -C` makes `PYTHONPATH=src` that tree's `src`). The branch side is the build with `loop_tables()` a plain `static` (below):

```bash
make -C <dir> py-benchmark PYTEST_ARGS="-k 'test_iterated_literal_eval_benchmark or test_iterated_literal_benchmark or test_iterated_brute_benchmark or test_iterated_closed_benchmark or test_calc_eval_benchmark' -p no:cacheprovider --benchmark-json=<side>.json"
```

### Iterated Sum Literal Eval

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 17.37 | 16.24 | -1.13 | -6.5% |
| medium | 43.48 | 37.53 | -5.95 | -13.7% |
| complex | 59.37 | 50.23 | -9.14 | -15.4% |
| heavy | 226.05 | 201.73 | -24.32 | -10.8% |
| sick | 220.53 | 185.88 | -34.65 | -15.7% |

### Iterated Sum Literal

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 17.50 | 16.36 | -1.14 | -6.5% |
| medium | 42.44 | 38.40 | -4.04 | -9.5% |
| complex | 60.54 | 51.63 | -8.91 | -14.7% |
| heavy | 219.88 | 207.43 | -12.45 | -5.7% |
| sick | 216.88 | 187.00 | -29.88 | -13.8% |

### Iterated Sum Brute

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 7.84 | 7.70 | -0.14 | -1.8% |
| medium | 14.29 | 13.66 | -0.63 | -4.4% |
| complex | 34.17 | 30.60 | -3.57 | -10.4% |
| heavy | 119.04 | 109.51 | -9.53 | -8.0% |
| sick | 148.35 | 137.43 | -10.92 | -7.4% |

### Iterated Sum Closed

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 0.00406 | 0.00414 | 0.00007 | +1.8% |
| medium | 0.00684 | 0.00703 | 0.00019 | +2.8% |
| complex | 0.0149 | 0.0155 | 0.0006 | +4.3% |
| heavy | 0.0383 | 0.0380 | -0.0002 | -0.6% |
| sick | 0.1683 | 0.1671 | -0.0011 | -0.7% |

### Calc Eval

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 0.00116 | 0.00116 | -0.00000 | -0.3% |
| medium | 0.00201 | 0.00205 | 0.00004 | +2.2% |
| complex | 0.00142 | 0.00149 | 0.00007 | +4.7% |
| heavy | 0.2446 | 0.2349 | -0.0097 | -3.9% |
| sick | 0.3466 | 0.3351 | -0.0115 | -3.3% |

The `Iterated Sum Closed` medians of `b4a2017` over seven runs this session span `3.94` to `4.26 µs` (simple), `6.75` to `7.02 µs` (medium) and `14.9` to `15.6 µs` (complex); the branch's `4.14`, `7.03` and `15.5 µs` sit inside or at the edge of that spread.

### The first build: a `thread_local` pointer, replaced

The first build declared the tables pointer `thread_local`, as `deadline()` in `deadline.cpp` is. In the Python module every read of it calls glibc: `rpn_of` began with `lea ...(%rip),%rax; call *(%rax); mov %fs:(%rax),%r9`, and the call went to `_dl_tlsdesc_dynamic_xsavec` in `ld-linux-x86-64.so.2` (gdb, one evaluation of `\sum_{n=1}^{1000000} n^{2}`). `native_probe` links the same `calc_core` objects into an executable, where the read is one instruction, so it showed the closed bodies `10` to `30 ns` slower while the module showed `+4.7%` to `+9.0%` on `Iterated Sum Closed` and `+3.2%` to `+5.3%` on `Calc Eval` (one run a side). A closed sum reads the pointer six times by the code (the top `eval_row`, the two limits, `rpn_of(body)`, `TablesScope` on and off) and gains nothing from it.

A plain `static` is read with one `mov ...(%rip)` in the module (`objdump -d` of `rpn_of`). It is correct because evaluations run one at a time: the loop variable is written into the shared `static` `session_vars()` on every step, no binding releases the GIL, `src/native` starts no thread, and the one `QThreadPool` job in `src/tcalc` renders a picture.

```bash
objdump -d --no-show-raw-insn -C src/calc_native.cpython-314-x86_64-linux-gnu.so | grep -A6 "<tcalc::eval::rpn_of(.*)@@Base>:$"
gdb -q -batch -ex "break tcalc::eval::rpn_of" -ex run -ex "stepi 5" -ex "info symbol \$pc" --args <python evaluating one closed sum>
```

### `closed_form_taken_flag()` as a plain `static`: tried, reverted

The test-only hit flag in `iterate`'s closed-form block (`eval.cpp`) is `thread_local`, so every closed sum writes it through the same glibc call. As a function-local `static`, `closed_form_taken()` turned from `lea ...(%rip),%rax; call *(%rax); movzbl %fs:(%rax),%eax` into `movzbl ...(%rip),%eax; ret`; Debug `make native-test` 13449 passed, `test_eval_e2e.py` 1285 passed.

One `make py-benchmark` run against the branch run before it (both with `loop_tables()` a `static`):

#### Iterated Sum Closed

| case | thread_local flag median ms | static flag median ms | median diff ms | median diff % |
|---|---|---|---|---|
| simple | 0.00414 | 0.00430 | 0.00017 | +4.0% |
| medium | 0.00703 | 0.00732 | 0.00028 | +4.0% |
| complex | 0.0155 | 0.0159 | 0.0004 | +2.7% |
| heavy | 0.0380 | 0.0400 | 0.0019 | +5.1% |
| sick | 0.1671 | 0.1744 | 0.0073 | +4.4% |

It shows no gain. Between those two runs the groups that never write the flag moved as much (`Iterated Sum Brute` `+0.8%` to `+5.6%`, `Calc Eval` `+0.1%` to `+6.2%`), so the drift between single runs is about `5%`. The same-tree module swap of the `thread_local` pointer put six such calls at `+0.31` to `+0.33 µs` on the medium closed sum, about `50 ns` a call, so the one call the flag costs is about `1.2%` of the simple closed sum (`4.1 µs`), `0.7%` of the medium one and `0.03%` of the sick one: below what single runs can show. Reverted by the human agent on 2026-12-16; the flag stays `thread_local`.

The same bodies without the binding, measured with the first build (in the executable its `thread_local` read is one instruction, as the `static` one is), run in two rounds:

```bash
<dir>/scripts/native_probe eval <bodies> --no-closed-forms --unit rad --time 20
```

The `native_probe` bodies, in the table's order: the five of `ITERATED_LITERAL_EXPRESSIONS` and the five of `ITERATED_SUM_BRUTE_EXPRESSIONS` over `\sum_{n=1}^{20000}`, then `\sum_{n=1}^{200} \sum_{m=1}^{100} (0.5m^{2}+1.5n)`, `\sum_{n=1}^{2000} \sum_{m=1}^{10} (0.5m^{2}+1.5n)`, `\sum_{n=1}^{20000} \sum_{m=1}^{1} (0.5m^{2}+1.5n)`, `\sum_{n=1}^{20000} sin((n+1)/2)` and `\sum_{n=1}^{20000} (sin(0.5n+1.5)+cos(2.5n))`. The probe ran baseline then branch in round 1, branch then baseline in round 2.

### native_probe eval, without the binding

| case | b4a2017 median ms | branch median ms | median diff ms | median diff % |
|---|---|---|---|---|
| literal simple, round 1 | 17.73 | 16.72 | -1.01 | -5.7% |
| literal simple, round 2 | 17.53 | 16.53 | -1.00 | -5.7% |
| literal medium, round 1 | 43.02 | 38.80 | -4.22 | -9.8% |
| literal medium, round 2 | 42.72 | 37.38 | -5.34 | -12.5% |
| literal complex, round 1 | 59.52 | 52.48 | -7.04 | -11.8% |
| literal complex, round 2 | 58.30 | 49.36 | -8.94 | -15.3% |
| literal heavy, round 1 | 226.98 | 200.52 | -26.46 | -11.7% |
| literal heavy, round 2 | 219.73 | 198.27 | -21.45 | -9.8% |
| literal sick, round 1 | 222.72 | 186.77 | -35.94 | -16.1% |
| literal sick, round 2 | 209.27 | 183.33 | -25.94 | -12.4% |
| brute n, round 1 | 8.08 | 7.81 | -0.27 | -3.3% |
| brute n, round 2 | 7.68 | 7.87 | 0.19 | +2.5% |
| brute n^{2}, round 1 | 14.77 | 13.64 | -1.13 | -7.6% |
| brute n^{2}, round 2 | 13.97 | 13.80 | -0.17 | -1.2% |
| brute (2n+1)^{3}, round 1 | 35.73 | 30.04 | -5.69 | -15.9% |
| brute (2n+1)^{3}, round 2 | 35.14 | 30.13 | -5.01 | -14.3% |
| brute heavy, round 1 | 122.54 | 108.12 | -14.42 | -11.8% |
| brute heavy, round 2 | 119.67 | 105.98 | -13.69 | -11.4% |
| brute sick, round 1 | 149.60 | 130.79 | -18.81 | -12.6% |
| brute sick, round 2 | 148.31 | 130.17 | -18.14 | -12.2% |
| nested 200 x 100, round 1 | 41.81 | 36.87 | -4.94 | -11.8% |
| nested 200 x 100, round 2 | 40.90 | 35.90 | -5.00 | -12.2% |
| nested 2000 x 10, round 1 | 43.19 | 38.30 | -4.89 | -11.3% |
| nested 2000 x 10, round 2 | 42.41 | 37.75 | -4.67 | -11.0% |
| nested 20000 x 1, round 1 | 60.91 | 56.85 | -4.07 | -6.7% |
| nested 20000 x 1, round 2 | 58.72 | 56.62 | -2.09 | -3.6% |
| RAD sin((n+1)/2), round 1 | 59.12 | 53.88 | -5.24 | -8.9% |
| RAD sin((n+1)/2), round 2 | 59.99 | 52.28 | -7.71 | -12.9% |
| RAD sin(0.5n+1.5)+cos(2.5n), round 1 | 95.51 | 83.09 | -12.43 | -13.0% |
| RAD sin(0.5n+1.5)+cos(2.5n), round 2 | 96.53 | 81.23 | -15.30 | -15.8% |

## Each literal read once (plan Task 4): the trade-off, not taken (2026-12-16)

Task 4 would add a second table to `LoopTables`, an `std::unordered_map<const Token *, Value>` filled by a `literal_of` in `walk_rpn`'s `Number` arm, about 12 lines. Its gain and cost, from the numbers above; nothing new was run.

The gain:

- `literal_value` takes `26 ns` (`2.5e3`), `46 ns` (`0.5`), `61 ns` (`1.5e-5`) and `628 ns` (`0.1234567890123456789012`). A step of the literal simple body (`0.5n`, `17.37 ms` over 20000 steps) takes about `870 ns`, so its one literal is at most about `5%` of it.
- The B3 spike stored rows and literals; Task 3 stores rows only. Each against its own `b4a2017` run in `native_probe`, B3 then Task 3: literal simple `-7.3%`/`-7.8%` and `-5.7%`/`-5.7%`, medium `-13.7%`/`-15.0%` and `-9.8%`/`-12.5%`, complex `-17.0%`/`-17.2%` and `-11.8%`/`-15.3%`, heavy `-6.4%`/`-11.0%` and `-11.7%`/`-9.8%`, sick `-20.6%`/`-22.4%` and `-16.1%`/`-12.4%`. The brute bodies gain nothing over Task 3.
- So about 2 to 8 points on bodies with decimal literals, the most on the long literal of sick, and none on `Iterated Sum Brute`, `Iterated Sum Closed` or `Calc Eval` (the table is armed only in a brute loop). The two sets come from different sessions, and single runs drift by about `5%`.

The cost:

- A second table keyed by address, on the path every number of a brute body takes. A key is right only while its token lives for the whole loop, and the one break seen is this table: with it on while `try_closed_form` runs, `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(0.5m)+\sum_{m=1}^{4} cos(1.5m))` gave `19.900492509162724` for `16.173424387386035`.

Not taken (human agent, 2026-12-16): most of the gain sits inside the drift between single runs, against a second cache with the same correctness rule on a hotter path. `walk_rpn`'s `Number` arm keeps calling `literal_value`.
