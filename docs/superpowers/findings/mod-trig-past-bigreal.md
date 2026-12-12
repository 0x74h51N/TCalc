# mod and trig past BigReal's exact integers

mod, sin, cos and tan read an operand's lowest digits (the remainder of a division, the angle modulo a turn), so a digit BigReal lost is the whole answer, not one ulp of it (#291, #260).

## What BigReal holds (2026-12-10, master 2dcc808)

`scripts/probe eval --only eval`:

- `10^{75}+1` is held whole, 76 digits: `1000000000000000000000000000000000000000000000000000000000000000000000000001`.
- `10^{100}+1` is held as `1e+100`; `2^{300}` as `2.03703597633448608626844568840937816105146839366593625063614044935438129976e+90` (75 digits, exact `...9976336...`).
- So the digits held past $10^{72}$ depend on the value; 73-digit random integers were wrong in mod on 149 of 200 rows (#291's body). Whether a BigReal past $10^{72}$ is the integer typed cannot be read off its value: `10^{100}` typed and `10^{100}+1` rounded are the same `1e+100`.
- Neither Boost 1.90 nor the code tracks whether an op rounded: `cpp_dec_float` has only the type-level `numeric_limits::is_exact = false` (`cpp_dec_float.hpp:3672`). MPFR reports it per op but is not a dependency (no `mpfr.h` on the build machine).

## Why the answers are far from 1 ulp

- `sin(10^{100}+1)` is `-0.9821496729099863`; the held `1e+100` gives `sin(10^{100})`, `-0.3723761236612767` (python-flint, 500 digits).
- A reference that reads the input as a double answers a third number: the double `1e100` is `10000000000000000159028911097599180468360808563945281389781327557747838772170381060813469985856815104`, its sine `-0.3806377310050287`. The same for `1e52` (`0.7124306634044477`, the integer's `0.07860520816870216`) and `1e75` (`0.66339975236386`, the integer's `0.989151225168429`).
- intdiv reads the operand's size, not its low digits: past $10^{72}$ its quotient is within about $10^{-73}$ relative even of a rounded dividend (`intdiv(2^{300},999999937)` is `2.0370361046677606803...986823e+81`, exact `...986819632536`).

## Where the trig kernels lose

- RAD: `Calculator::sin(const BigReal &)` (`trig.cpp:306`) calls Boost's `sin`. Its `eval_sin` (`boost/multiprecision/detail/functions/trig.hpp:243`) counts the half turns $n$ at working precision and returns 0 once $n$ passes $1/\varepsilon$; the reduction itself runs in `transcendental_reduction_type` (3 times the digits, 150 for BigReal). The line is about $1.57 \cdot 10^{49}$: `sin(15·10^{48})` is right, `sin(16·10^{48})` is 0.
- DEG and GRAD: the double arm reduces modulo 360 or 400 first (`reduce_turn`, `trig.cpp:73`); the BigReal arm multiplies by $\pi/180$ with no reduction (`to_radians`, `:114`), so `sin(10^{60})` in DEG is 0 although $10^{60} \equiv 280 \pmod{360}$.

## Wide reductions measured (2026-12-10)

A throwaway C++ file (the probe tools have no wide type), `g++ -std=c++20 -O2`, Boost 1.90: the argument as a `cpp_int`, `k = trunc(x / (π/2))` and `x - k·π/2` in the wide type, then the BigReal sin or cos of the rest by `k mod 4`. Per call:

- `cpp_dec_float<150>`: `sin(10^{60})` 39 us, `sin(10^{75})` 45 us. Today's BigReal `sin(1e48)` is 9.4 us.
- `sin(10^{400})`: `cpp_bin_float<1700>` 83 us, `cpp_dec_float<500>` 1614 us.
- `sin(10^{4900})`: `cpp_bin_float<16700>` 4.6 ms, `cpp_dec_float<5000>` 681 ms.

Every value matched python-flint to 20 digits (`0.83038976521934266466`, `0.98915122516842896729`, `-0.99853823198309772292`, `-0.60217379350574447641`). The binary type is the cheap one at width.

## mod past $10^{72}$ on master 2dcc808

- `BigReal mod` is `trunc_div(a, b).rem` (`calc/internal/helpers.hpp:165`): the quotient is rounded to BigReal's digits, and `a - q·b` is what is left of the rounding.
- Wrong beside the body's rows: `mod(100!,101)` `4e+80` (exact 100), `mod(60!,61)` `1899999939` (60), `mod((-2)^{301},999999937)` `780000000999999937` (-736757109), `mod(2^{300},1/3)` `-2030000000000000000.333...` (0), `mod(2^{300},2.5)` `9999999999999997.5` (1), `mod(10^{1000000},7)` `1e+999928` (4), `mod(2^{300},3^{100})` `2.4660165465661616959474338716359e+47` (`246601654656616169594743387163586554207851467166`).
- gcd and lcm already read a power or factorial argument from its tokens in `cpp_int` (`fold_rule`, `read_int_row`, `power_arg`, `eval/exact.cpp:306` to `:420`), a power past `kMaxIntBits` as `HugePower` read with `powm`; `8^{4000/3}` is read as `2^{4000}` there.

## Token reading, literals and the baseline (2026-12-10, master 2dcc808)

- `trig_from_tokens` runs `scalar_of_tokens` (the closed forms' `classify_walk`) on every RAD argument that is a Paren, Latex or Const token. It holds sums, products and fractions exactly in `CppRat`, but a constant power only up to exponent 24 (`kMaxDegree`, `eval/closed_forms.cpp:687`): `10^{75}` declines there, and `!` declines always. It is no reader of large integers.
- That walk is most of a RAD trig call on a power: `sin(2^{5})` is 36270 ns in RAD, 11125 in DEG, where the token rule returns at once.
- `power_arg` (`eval/exact.cpp:356`) builds a `cpp_int` for every integer power under `kMaxIntBits`, `2^{5}` included, and `exact_factorial` loops for every n: gcd and lcm pay it; a rule on a hot path has to estimate the magnitude first.
- A typed integer literal past BigReal's digits is held rounded: `10000000000000000000000000000000000000000000000000000000000000000000000000000000000001` (86 digits) is `1e+85` (`native_probe literal`), and `mod` of it by 7 is `499999993` (exact 4), its sine `0`. A 78-digit literal is held whole. The token's text is the exact integer (`NumberToken::value`), and `literal.cpp:55` already splits a literal into digits and a power of ten.
- Baseline, `scripts/native_probe eval --time 2000`, median ns: RAD `sin(2)` 4758, `sin(2.5)` 6143, `sin(10^{75})` 46300, `sin(10^{100}+1)` 56586; DEG `sin(10^{75})` 40236; `mod(30,7)` 6752, `mod(2^{300},7)` 43120.

## Review of the plan (2026-12-10, master 2dcc808)

- `std::numeric_limits<BigReal>::epsilon()` is `1e-49`, so `1/epsilon` is `1e49`, under Boost's own line. Converting a decimal BigReal to `cpp_bin_float<512>` is exact: `1e60` and the held `10^{60}/7` come back digit for digit, and the reduction in that type gives `sin(1e60)`, `sin(1.6e49)`, `sin(1e71)` and the held `10^{60}/7` equal to python-flint at 50 digits (throwaway C++, the same flags as above).
- BigReal's factorial is exact below `10^{72}`: `40!` and `54!` equal python-flint in every digit, so the reader may leave a factorial below the line to the value path.
- `∠` has a BigReal arm (`Calculator::polar(const BigReal &, AngleUnit)`, `trig.cpp:265`) on Boost's `cos` and `sin`: `∠(10^{60})`, `∠(10^{400})` and `∠(3·10^{80})` are `1` in RAD, `∠(10^{60})` is `1` in DEG.
- The BigReal `tan` has no pole check: `tan(10^{20}+170)` in DEG, a quarter turn, is `5928564638774606663858960926322797160876457690865999294.14...`, where the double `tan(9.0e1)` is a Math error (`trig.cpp:281`).
- `mod(2^{3},[1,2])` and `mod([1,2],3)` are the Invalid `mod is not defined for a list or point` of `call_operands` (`eval.cpp:748`); a call rule that calls `apply` itself would answer a Math error instead.

## Task 1 under review (2026-12-10, branch fix/mod-trig-past-bigreal, uncommitted)

- False hypothesis: building the `cpp_int` of a small power or factorial is the slow path. Measured with `scripts/native_probe eval --unit RAD --time 2000`, branch with the 10^71 line against master 2dcc808 (ns): `gcd(2^{5},12)` 17298 / 12225, `gcd(2^{70},12)` 45574 / 12399, `gcd(2^{200},12)` 44386 / 13477, `gcd(25!,12)` 36626 / 10627, `gcd(50!,12)` 34941 / 12166, `gcd(2^{240},12)` 13973 / 13118. The direct `cpp_int` is the fast path; the value path below the line (`apply` Pow, the int64 overflow and BigReal retry, then `whole_operand` reading the text back) costs 2.9 to 3.7 times as much.
- `parse_decimal_parts` (`eval/literal.cpp`) reads the exponent with `std::stoll`, which throws `std::out_of_range` past int64 and ends the process. On master 2dcc808 `1.5e9999999999999999999999` alone already does (`exact_decimal` calls it for a literal with a dot); `1e9999999999999999999999` alone is `inf` and `gcd(1e9999999999999999999999,3)` is `gcd is only defined for integers`. With Task 1's literal reading the gcd row ends the process too.
- `parts.exponent + digits - 1` overflows for an exponent at int64's top: `gcd(10e9223372036854775807,3)` is `3` on the branch.
- `parse_decimal_parts` keeps trailing zeros in the digits: `1.0e10000` gives digits `10`, so `gcd(1.0e10000,3)` is `needs multiprecision mode` while `gcd(1e10000,3)` is `1`.

## Where a line belongs (2026-12-10, branch at 93397f7 plus Task 2's uncommitted kernel line)

- A line in the BigReal mod kernel refuses an exactly held literal too: `mod(9e400,3e400)` and `mod(1e400,1e399)` (`test_bigreal_exact_results`, from f6b340a) are `0` on master and `needs multiprecision mode` with the line. They are the only rows that change: with the line in, `test_eval_e2e.py` 2 failed and 1182 passed, `test_reductions_e2e.py` 86, the other e2e files 185, `tests/py/e2e/ui` 1601 (12 xfailed, 4 xpassed), `tests/py/smoke` 10881, native 13381 all passed.
- The kernel sees a value; the token is what tells a typed integer from a rounded one. Every mod goes through `eval_call` (mod is a call only, two arguments), so its `from_call` rule runs before `apply`. Every sin, cos, tan and `∠` of a BigReal goes through `apply`, except `promote_range`'s rerun (`eval.cpp:189`, only for a double or Complex result out of range) and the closed-form trig sum, which works in double (#334). Python calls `calc_native.apply` only for the memory sum (Add).
- After `coerce` every operand of mod is a BigReal once one is (`native_probe promote mod int:5 big:1e80`: `BigReal BigReal 5 1e+80`), so a line on the first operand alone leaves `mod(5,10^{80})` its `5`.
- `apply` already gates ops by a trait of their row (`ops::Trait`, `parser/pub/ops.hpp:944`); `TraitMask` is 8 bits and holds 6.
- A typed literal is held whole in BigReal up to at least 76 significant digits, integer or with an exponent (`native_probe literal`, 72 to 76 digits compared with Decimal), and rounded at 80 with an exponent and at 81 as an integer. Its whole value reads back exactly with `whole_of` (`calc/number_theory.cpp:32`, the text of the held digits).
- The kernel's mod is wrong past $10^{72}$ even on a dividend it holds whole, when the quotient has more digits than BigReal holds (`trunc_div` rounds it): #291's 73-digit rows. So a literal past the line is answered in `cpp_int`, not by the kernel.
- `fold_half_turns` and `fold_to_quarter` (`calc/internal/helpers.hpp:249` to `:300`) already turn a quadrant and the rest into `HalfTurns{sin, cos}`, folding at an eighth turn for accuracy; `HalfTurns` has no other user.
- The BigReal value rule for DEG reads `to_rational`, which takes an Int64 or a Rational only (`value.hpp:82`), so a BigReal angle in DEG reaches the kernel.

## Timing a change (2026-12-10)

- `make native-build` builds Debug (`NATIVE_BUILD_TYPE ?= Debug`, `makefile:62`), and `scripts/native_probe` runs that build. Debug times are 15 to 25 times Release's (`2+3` 8123 ns against 483) and magnify a call's cost; a timing gate is read on `make native-build NATIVE_BUILD_TYPE=Release`, in both trees.
- Two Release builds differ by 2 to 3 % on a path neither touched: Task 1's tip (93397f7) against master 2dcc808 on `mod(30,7)`, 276 and 281 ns against 270 and 273, though Task 1 changes nothing on it. That is the noise floor of a comparison across builds.
- Task 2's mod rule, before its early exit, cost `mod(30,7)` 17 to 20 ns: with the row removed 279 and 284 ns, with it 299 and 300 (Release, A/B on the same tree). Copies of the `Arg` on return were not it (removing them changed nothing). A first check that leaves on a lone short number, letter or constant, as `trig_from_tokens` does (`eval/exact.cpp:71`), brings it to 286 ns against master's 279.
- Release, ns, branch against master: `mod(2^{5},7)` 632 to 649 against 676; `mod(2^{70},7)` 2836 against 4907; `mod(2^{300},7)` 823 against 5088 (master's is also wrong); `gcd(2^{5},12)` 551 to 563 against 531 to 541, `gcd(2^{70},12)` 600 to 613 against 575 to 593.

## The width ladder (2026-12-10)

One reduction (`trunc(x / half_pi)`, the rest to BigReal, its sine), throwaway C++, `g++ -O2`, Boost 1.90, microseconds: `10^{75}` 12 at 512 bits, 15 at 1024, 21 at 2048, 42 at 4096, 295 at 16896; `10^{200}` 13, 20, 36, 307 from 1024 up; `10^{400}` 21 at 2048, 40 at 4096, 318 at 16896; `10^{1000}` 35 at 4096, 306 at 16896. Three widths (512, 4096, `kMaxIntBits + 256`) keep every argument within 3840 bits under 45 us; 1024 and 2048 would save at most 20 us there.

## Whole-branch review (2026-12-10, branch at e782761)

- Four regressions against master 2dcc808, from `scripts/native_probe eval --unit RAD` on Release builds of both trees (branch / master): `mod(1e400,3e400)-1e400` `-1e+328` / `0`; `mod(2^{300},i)` and `mod(10^{72}+1,i)` `needs multiprecision mode` / `unsupported operand type for mod`; `mod(2^{300},0e0)` `needs multiprecision mode` / `Math error`; `mod(2^{300},2e0)` `needs multiprecision mode` / `0`.
- Causes: `cpp_rat_to_big` builds `BigReal` from a `cpp_int`, which leaves noise in the guard digits of a 400-digit remainder (`item_of` rounds from the leading digits and does not); `mod_rule` declined only a Collection divisor; `exact_divisor` read no double; `apply` threw before `coerce` could report an operand mod has no arm for. All four answer as master after the fix, with rows in `test_eval_e2e.py`.
- Not regressions, then fixed on the branch: `mod(1e100,3e-308)` was `1e+24` on both trees. The cause is the BigReal mod kernel: past BigReal's digits in the quotient, `trunc_div`'s remainder is its rounding, about `|a|·1e-72`, larger than the divisor even after its one step (`scripts/native_probe kernel mod big:1 big:3e-400`: `1e-72`, the answer `1e-400`; on master `mod(1e-400,3e-475)` `9.97e-473`, `mod(1e-400,3e-490)` `9.99999999999999997e-473`, while `mod(1e-400,3e-472)` is the right `1e-472`). It was reached directly (`mod(1,3e-400)`) and through `widen_escaped`'s BigReal rerun of a subnormal `fmod` (`mod(1e100,3e-308)`).
- First fix, dropped: a line on the quotient, `past_exact_digits(quot)`, threw on exact quotients too (`mod(10^{71},1/10)`, `mod(54!,1/10)`, `mod(1,1e-400)` are `0` on master), and the rerun turned `mod(1e0,1e-308)` (master's double `3.198766609527795e-309`) into nmm. As built: the kernel throws `kNeedsMultiprecision` when the remainder is still not below the divisor, and `widen_escaped` keeps the double result of an op with `ReadsLowDigits` whose first operand is a double of at least 1, since `fmod` is exact below `DBL_MIN` too (`mod(1e100,3e-308)` is the double `4.54991815026174e-309`, no BigReal rerun: `mod(1e0,1e-308)` 1052 ns against master's 2665). `mod(1e-310,3e-311)` keeps its rerun, `1e-311`.
- A literal with `E` or leading zeros past 72 typed digits (`…E400`, `000…1e400`) is `needs multiprecision mode` on the branch and a wrong number on master: `tcalc::detail::significant_digits` looks for `e` only and counts leading zeros. Changing it, dropped: `parse_real` (`literal.cpp:178`) relies on the leading zeros it counts to send `0.000…1` (330 zeros) to BigReal; counted right, the literal became `0.0`.
- A literal dividend with an exponent cost 110 ns more than master (Release, `--time 3000`, ns, branch / master: `mod(92e0,3)` 470 / 351, `mod(1e5,7)` 450 / 342). False hypothesis: the second parse, `held_literal`'s `literal_value` and then the call's own. Reading the literal once through `eval_row` and handing its value to `apply` was 490 ns; declining without reading it was 376. The cost was `eval_row`, which shunts a lone token, where the call's `eval_element` (`eval/eval.cpp`) walks it as it stands. `mod_rule` now evaluates its two arguments with `eval_element`, out of `eval.cpp`'s anonymous namespace: `mod(92e0,3)` 392 against 372, `mod(1e400,7)` 1970 against 1972, `mod(2^{300},7)` 845 against 5250.

## Task 6 timing (2026-12-11, branch at 1a20238 plus Task 6, Release)

- `scripts/native_probe eval --time 3000`, ns, branch / master 2dcc808: `sin(2)` 232 / 227, `sin(π/6)` 896 / 914, `sin(2^{5})` 2639 / 2662, `sin(1e5)` 288 / 287, `∠(2)` 233 / 236, `∠(2^{5})` 646 / 628; DEG `sin(30)` 230 / 231, `sin(45.5)` 327 / 327, `sin(2^{5})` 656 / 627. `--time 20`, us: `\sum_{n=1}^{1000} sin(n^{2})` RAD 1903 / 1871, DEG 370 / 368; `\sum_{n=1}^{1000} sin(n^{1/2})` RAD 4275 / 4267, DEG 2759 / 2757; `\sum_{n=1}^{1000} sin(n)` RAD 1063 / 1060. One `--time 20` run gave DEG `sin(n^{2})` 546 us; rerun, 370: a single run of 20 is not a gate.
- False start: reading every power, factorial and long literal argument from its tokens first. `\sum_{n=1}^{1000} sin(n^{1/2})` RAD 4.80 ms against 4.25, DEG 3.74 against 2.83 (the reader evaluates the base and exponent, finds no integer, and the call evaluates the power again); `sin(1e5)` 322 against 286 (21 ns of it the token checks before the reader, measured with a variant that declines unread).
- Review of Task 6 (2026-12-11), verified: `angle_of` evaluated any token the infix lookahead hands it, a stray close paren too: `sin 2 )` and `∠ 2 )` were `Operand stack empty`, master's `0.9092974268256817` and `(-0.4161468365471424+0.9092974268256817j)`. It now looks at a power, a factorial or a long literal only. A `plain_operand` that also kept a constant out of the first exit cost `mod(π,3)` 276 against 257 ns; the first exit is mod's own again. Retimed, `--time 20000`, three alternating runs, ns, branch / master: `sin(2)` 230 to 231 / 225 to 227, `∠(2)` 230 to 232 / 225, DEG `sin(30)` 245 to 246 / 239 to 240, `mod(π,3)` 266 to 268 / 257 (mod's rule, committed, has no counterpart on master). `--time 30`, us: `\sum_{n=1}^{1000} sin(n^{1/2})` RAD 4113 / 4114, DEG 2804 / 2766; `\sum_{n=1}^{1000} sin(n^{2})` RAD 1850 / 1832, DEG 366 / 369. `sin(10^{75})` 25 us, `sin(10^{400})` 57 us (master 5.4 and 3.5, both wrong).

## Whole-branch review of Task 6 (2026-12-11, branch at d658e12, Release)

- Kernel: `scripts/native_probe kernel --unit RAD sin big:inf` threw `Could not convert NaN to integer.` (master `nan`), as did `big:1e1000000000` (master `0`): `past_boost_line` sent a non-finite or out-of-`Wide<512>` BigReal to the wide reduction. Only a direct kernel call reaches it; `apply` answers nmm first. The wide reduction now stops at 10^72.
- `apply(Sin, [BigReal 1e80, i])` threw `std::get: wrong index for variant` (master `0+0i`): coerce lifts the BigReal beside a complex. The line is now read in full before coerce.
- gcd paid an `abs` copy per argument and one in `item_of` before its int64 return: `gcd(2^{5},12)` 585 to 597 against 554 to 574 ns, `gcd(2^{70},12)` 636 to 650 against 607 to 614. Boost's `gcd` and `lcm` take a signed `cpp_int`; without the copies, 563 to 564 against 553 to 554, and 614 to 616 against 605 to 607 (three alternating runs, `--time 20000`).
- `held_literal` built below `2^{16384}`, gcd below `2^{16385}`: `mod(2^{16384},7)` was `2` and `mod(2e4932,7)` nmm. Both now `2`. `sin(2e4932)` and `sin(2^{16384})` through the widest reduction (16640 bits) agree with `scripts/probe ref` to 67 and 62 digits, so `kWideBits` keeps its width.
- `mod(92e0,3)` 388 to 391 against 351 ns after `held_literal` takes the text its caller found: the literal read costs it, not the second `long_literal`.

## Performance gate (2026-12-11, branch 4552a80 against master 2dcc808, Release)

`scripts/native_probe eval --time 2000`, three alternating runs, ns, branch / master:

- Below the line: `sin(2)` 233 / 225 to 227, `sin(2.5)` 309 to 310 / 308 to 310, `sin(2^{5})` 2667 to 2693 / 2629 to 2730, `mod(30,7)` 294 to 295 / 279 to 280, `gcd(2^{5},12)` 562 to 593 / 553, `gcd(2^{70},12)` 612 to 647 / 604 to 607, `gcd(25!,12)` 557 to 598 / 554 to 556; DEG `sin(2)` 243 to 245 / 234 to 235, `sin(2.5)` 328 to 342 / 317 to 323, `sin(2^{5})` 635 to 636 / 639 to 652.
- Past it, with its cost: `mod(2^{300},7)` 863 to 880 / 5189 to 5194 (and right); `sin(10^{75})` 25.0 to 25.2 us / 5.4 to 5.5 (master's 0); DEG `sin(10^{75})` 15.0 to 15.2 us / 5.3 to 5.5 (master's 0); `sin(10^{100}+1)` is nmm in both units (master's 0, 5.7 to 5.9 us).
- The rows below the line are 3 to 5 % over master where the token rule now runs: `mod(30,7)` and `sin(2)` pay the first exit, DEG `sin(2)` the call into `angle_of` that master's DEG skipped. Two Release builds differ by 2 to 3 % on an untouched path (above).
- `make py-benchmark`, run once on each tree one after the other: the branch 316 passed, master 301 passed and 15 errors (its worktree has no `tests/benchmark/.fixtures/history.dat`; the theme and history benchmarks need `scripts/seed_history.py`). Of 301 medians compared, 21 came out more than 10 % slower on the branch, all in `test_collection_pipeline.py`, up to 2.2 times. Rerun alternately, twice each (`PYTHONPATH=src ./.venv/bin/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -q -s -k ...`), the `assign` rows are within noise (`heavy-max-zero-mean` 189 and 178 us against 179 and 173, `heavy-mean-with-zero` 311 and 287 against 282 and 379): the first gap was the runs' different conditions. Three `hot` rows stay 4 to 6 % over: `medium-min-past-2-53` and `medium-max-past-2-53` 98 and 98 us against 92 to 95, `complex-var-past-2-53` 1022 and 1047 against 985 and 986. The cause is not located; the branch changes `eval_element`'s argument, which every element of a list goes through.

