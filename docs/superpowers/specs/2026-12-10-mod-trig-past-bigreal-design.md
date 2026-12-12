# mod and trig of an integer past BigReal's digits

Issues #291 (mod) and #260 (sin, cos, tan, and `∠`, which reads the same sine and cosine), milestone 22 (First release), two tasks of one branch, `fix/mod-trig-past-bigreal`. Measured on 2026-12-10 on master 2dcc808 with `scripts/probe eval --only eval` and `scripts/probe ref`; the measurements and the cost of a wide reduction are in [findings/mod-trig-past-bigreal.md](../findings/mod-trig-past-bigreal.md).

## Why

mod, sin, cos and tan read an operand's lowest digits: the remainder of a division, the angle modulo a turn. When BigReal has lost a digit of the operand, or the kernel loses one on the way, the answer is not one ulp off but an unrelated number: `mod(2^{300},999999937)` is `-340000000999999937` (exact `868378523`), `sin(10^{60})` is `0` (exact `0.8303897652193427`). Every such answer TCalc can give within 1 ulp it gives; `needs multiprecision mode` is left only where the operand itself may already be a rounded one.

## Goals

- A power or a factorial written as the operand (`10^{81}`, `2^{300}`, `8^{4000/3}`, `100!`, signed or in parens) is read from its tokens as the exact integer, as gcd and lcm read it, and mod, sin, cos, tan and `∠` answer that integer: mod exactly, trig within 1 ulp.
- A lone literal BigReal holds whole (a BigReal literal of at most 72 significant digits: `9e400`, `1e400`) is answered the same way, from its held value.
- A BigReal operand below $10^{72}$, where BigReal holds every integer, gets its answer: trig within 1 ulp in RAD, DEG and GRAD; mod as today (right already).
- A BigReal operand at or past $10^{72}$ that was computed (a sum, a product, a variable) gives `needs multiprecision mode` in mod and in trig, as gcd does: its value cannot tell `10^{100}` from a rounded `10^{100}+1`.

## Non-goals

- intdiv: its quotient reads the operand's size, so past $10^{72}$ it is within about $10^{-73}$ relative even of a rounded dividend (`intdiv(2^{300},999999937)` is `2.0370361046677606803...986823e+81`, exact `...986819632536`). It stays as it is; #291's title loses it.
- A literal BigReal may not hold whole (more than 72 significant digits; 86 typed digits are held as `1e+85`) is `needs multiprecision mode`, as a computed BigReal is. A literal that is a double (`1e100`) stays the double master makes of it (`mod(1e100,7)` is `2.0`, the double's remainder, where the integer gives `4`). A literal's text is never parsed here: `parse_decimal_parts` ends the process on an exponent past int64 (#333).
- Complex and BigComplex trig.
- Tracking whether a BigReal is the exact integer typed (a flag on the value, or a `cpp_int` arm). Rejected by the human agent on 2026-12-10: it would touch every arm of `tcalc::Value`, every kernel, `coerce`, the collections, the variable store and the bindings for one class of operand. #275's mode is where these get the exact answer.

## Anti-goals

- A silent wrong number. Where TCalc cannot know the operand, it says `needs multiprecision mode`; it never answers the rounded value's remainder or sine.
- An ordinary sin or mod paying for this: the line is one trait test and one comparison in `apply`, the wide reduction runs only past $1/\varepsilon$, the token reading only on a power, a factorial or a long literal token; gcd and lcm keep master's reader, speed and results.

## Decisions (human agent, 2026-12-10)

- Within 1 ulp is the goal; `needs multiprecision mode` only where 1 ulp cannot be reached without knowing digits BigReal lost.
- A computed BigReal at or past $10^{72}$ (a sum, a product, a variable) gives `needs multiprecision mode` in mod and trig; the value type is not changed to tell it apart.
- A power or a factorial operand is read from its tokens in `cpp_int`, with the code gcd and lcm use.
- (After the review of 2026-12-10.) The shared reader gains only the sign. It draws no line and reads no literal: below $10^{72}$ the direct `cpp_int` is gcd's fast path (a line there made gcd 2.9 to 3.7 times slower, findings).
- (2026-12-10, after Task 2's kernel line refused `mod(9e400,3e400)`.) The line is not in a kernel: the kernel sees a value and cannot tell an exactly held literal from a rounded sum. It is in `apply`, the eval layer, as a trait of the op's row; the exact layer, which sees the tokens, answers first what they prove exact (a power, a factorial, a literal held whole).
- #291 and #260 are separate tasks.
- The rows #275 leaves to its mode (the computed BigReal past $10^{72}$) go into #275's list; the GitHub edit is shown before it is made.
- (After the second review, 2026-12-10.) The exact layer answers only an exact integer at or past $10^{72}$; below, the value goes on the path master takes, so master's arms stay (`mod(2^{5},1e1)` the float `2.0`, `mod(2^{70},7)` the BigReal `2`). `apply` reads the first operand as it arrived, before `coerce` lifts a double: `mod(1e100,1e400)` stays master's `1e+100`.

## Approaches

For telling a typed integer from a rounded one past $10^{72}$:

- A. Answer the held value always. `sin(10^{75})` right, `sin(10^{100}+1)` silently `sin(10^{100})`, about $10^{15}$ ulp off. Rejected: the bug class itself.
- B. Carry an exactness flag or an exact integer arm on the value. Separates every case; rejected for its reach (Non-goals).
- C. Read the operand from its tokens when it is a power or a factorial, where the exact integer is known before any rounding; a computed BigReal past $10^{72}$ is `needs multiprecision mode`. Chosen: the reader exists (`fold_rule`, `read_int_row`, `power_arg`, `eval/exact.cpp:306` to `:420`), it costs a `powm` or a `cpp_int` remainder, and it covers the forms the issues and the findings show.

For where the line is drawn (findings, run on every suite):

- In each BigReal kernel. Refuses an exactly held literal too: `mod(9e400,3e400)` and `mod(1e400,1e399)`, right on master, become nmm. Rejected.
- In `apply`, on the first operand as it arrived (before `coerce`), for the ops whose row carries the trait, after the exact layer has answered what the tokens prove. Chosen: every mod is a call and every BigReal sin, cos, tan and `∠` goes through `apply`; the trait mechanism exists (`ops::Trait`, `parser/pub/ops.hpp:944`).

For the wide RAD reduction (findings, measured per call):

- Boost's `eval_sin` already reduces at 150 digits but counts the half turns at 50, so it stops at about $1.57 \cdot 10^{49}$ and returns 0.
- `cpp_dec_float` at width: `sin(10^{400})` 1614 us at 500 digits, `sin(10^{4900})` 681 ms at 5000.
- `cpp_bin_float` at width: 83 us and 4.6 ms. Chosen: the same Boost library, a binary type sized to the argument.

## Task 1: mod (#291)

### Design

As built (commits 4346160 to b204b23, 8a2281b, and the whole-branch review's round; the review of 2026-12-10 cut a first version that copied existing helpers):

- `mod_rule`, a `from_call` row for `OpId::Mod` in `kExactRows` (`eval/exact.cpp`), beside gcd's `fold_rule`. It declines, before evaluating anything, on a wrong argument count (`mod(2^{3})`), an empty argument (`mod(2^{3},)`), and a lone short number, letter or constant (`plain_operand`; 20 ns of `mod(30,7)` without it, findings). It reads the dividend with gcd's `int_row` and `read_int_row`, else, a long literal (`long_literal`), with `held_literal`; anything else declines.
- `held_literal`: a lone Number token (a leading `-` and parens allowed, `long_literal`), long or with an exponent, whose value (the argument evaluated once, with the call's `eval_element`, and the text `long_literal` found) is a whole BigReal under $2^{\text{kMaxIntBits}+1}$, gcd's bound with at most `kExactBigDigits` significant digits (`tcalc::detail::significant_digits`); then `whole_of` gives its integer, signed. Its exponent is never parsed (#333). Each test has its input: `1e100` is a double, `1e-400` is not whole, `1e10000` is past the bit bound, 86 typed digits are not held whole.
- The reader keeps the sign: `IntRow::negative` for a leading `-` (`int_row` drops it today, and gcd reads the magnitude), a negative base at an odd exponent in `power_arg`, `HugePower::negative`; `negated` puts the row's minus on the arm read. gcd's fold reads the signed integer: Boost's `gcd` and `lcm` take the sign off. `NotInteger` is master's: the rule declines on one (`mod(2.5^{3},…)`) and the call evaluates it.
- The divisor is evaluated (`eval_element`); one off the reals declines (`is_num_or_big`), so the call reports its own error: `mod(2^{3},[1,2])` the Invalid error, `mod(2^{300},i)` `unsupported operand type for mod`.
- Below $10^{72}$, or a dividend read as a value, `apply` takes the dividend's value (`value_from_big_rational`, `eval/closed_forms.cpp:153`) and the divisor: master's path and arms (`mod(2^{5},1e1)` the float `2.0`, `mod(2^{70},7)` the BigReal `2`).
- Past it, `exact_divisor` reads the divisor as an exact rational: `const_coeff` (`7`, `1/3`, `2.5`), a whole double below $2^{53}$ (`2e0`; `0e0` is the Math error), a whole BigReal below $10^{72}$ (`3^{100}`), or past it `held_literal` (`3e400`); its sign never reaches the remainder. Any other divisor (`π`) is `kNeedsMultiprecision`; zero is `require`'s Math error.
- The remainder of a divisor `p/q` (`exact_rest`): `(n·q mod p)/q` for a built integer n, or `huge_mod` for a `HugePower`, `(powm(m, e, |p|)·(q mod |p|)) mod |p|` over q. At or past $10^{72}$ (a held divisor, `mod(1e400,3e400)`) it goes through `item_of`, which rounds it from its leading digits: `BigReal` of a `cpp_int` puts noise in the guard digits (`mod(1e400,3e400)-1e400` was `-1e+328`). Below, `cpp_rat_to_big` (`eval/closed_forms.cpp:140`, out of its anonymous namespace), which a fraction's remainder needs. Either is a BigReal, master's arm past $10^{72}$.
- The line (commit 8a2281b): a `Trait::ReadsLowDigits` on the rows of mod, sin, cos, tan and `∠` (`parser/pub/ops.hpp`); `apply` (`eval/eval.cpp`) throws `kNeedsMultiprecision` when the first operand, as it arrived, is a BigReal at or past $10^{72}$. It reads the operand before `coerce` lifts a double and throws after it, so an operand the op has no arm for keeps `coerce`'s error (`mod(10^{72}+1,i)`). One template, `calc_detail::past_exact_digits`, answers that for a BigReal and a `cpp_int`, for `apply`, `mod_rule` and `whole_operand` (`calc/number_theory.cpp`), which built the same $10^{72}$ before. The BigReal mod kernel keeps one on its remainder: one still not below the divisor after `trunc_div`'s step is the quotient's rounding (`mod(1,3e-400)` was `1e-72`), and is `kNeedsMultiprecision`; an exact quotient past $10^{72}$ keeps its answer (`mod(10^{71},1/10)` is `0`). `promote_range` keeps the double result of an op with the trait whose first operand is a double of at least 1: `fmod` is exact below `DBL_MIN` too, and a rerun from the shortest text reads other numbers (`mod(1e100,3e-308)` was `1e+24`).
- `promote_range` reruns a double result of zero in BigReal when an operand was not zero (`escaped_double_range`, `eval/eval.cpp:150`), from the operand's shortest decimal: for sin and tan in DEG a zero from a double of at least 1 is an exact multiple of a turn, not an underflow, and the rerun reads a different number. Master shows it: `sin(360*2e0^{100})` in DEG is `0.342...`; `sin(360*2e0^{250})` is `0.0` only because Boost's sine returns 0 past its line, which the kernel reduction ends. For an op with the trait, the double result of a first operand of magnitude at least 1 stands, zero or not, with no rerun.

### Cases

Expected: the exact value (python-flint, `scripts/probe ref`), a BigReal past the line as master's arm; nmm is `needs multiprecision mode`.

| Case | Expected | master 2dcc808 |
|---|---|---|
| mod(10^{81},7) | 6 (BigReal) | 299999993 |
| mod(10^{81},-7) | 6 (BigReal) | 299999993 |
| mod(2^{300},999999937) | 868378523 | -340000000999999937 |
| mod(-(2^{300}),999999937) | -868378523 | 340000000999999937 |
| mod((-2)^{301},999999937) | -736757109 | 780000000999999937 |
| mod(8^{4000/3},3) | 1 | 3e+1128 |
| mod(10^{1000000},7) | 4 | 1e+999928 |
| mod(100!,101) | 100 | 4e+80 |
| mod(60!,61) | 60 | 1899999939 |
| mod(2^{300},1/3) | 0 | -2030000000000000000.333... |
| mod(2^{300},2.5) | 1 | 9999999999999997.5 |
| mod(2^{300},3^{100}) | 246601654656616169594743387163586554207851467166 | 2.4660165465661616959474338716359e+47 |
| mod(10^{72},7) | 1 (BigReal) | 1 |
| mod(1e400,7) | 4 (BigReal) | 1e+328 |
| mod(9e400,3e400) | 0 (BigReal) | 0 |
| mod(1e400,1e399) | 0 (BigReal) | 0 |
| mod(10000000000000000000000000000000000000000000000000000000000000000000000000000000000001,7) | nmm | 499999993 |
| mod(10^{100}+1,3) | nmm | 999999999999999999999997 |
| mod(10^{80}+1,10^{40}+9) | nmm | 100000000 |
| mod(-(10^{80}+1),3) | nmm | -99999997 |
| mod(10^{80}/7,3) | nmm | 2 |
| mod(10^{72}+1,7) | nmm | 2 |
| mod(5,10^{80}) | 5 | 5 |
| mod(2^{5},1e1) | 2.0 | 2.0 |
| mod(2^{70},7) | 2 (BigReal) | 2 (BigReal) |
| mod(2.5^{3},[1,2]) | mod is not defined for a list or point | mod is not defined for a list or point |
| mod(1e100,1e400) | 1e+100 | 1e+100 |
| mod(1e-400,7) | 1e-400 | 1e-400 |
| mod(2^{3},[1,2]) | mod is not defined for a list or point | mod is not defined for a list or point |
| mod(2^{3},) | Invalid expression: empty element | Invalid expression: empty element |
| mod(2^{1000000},2.5) | 1 | 2e+300952 |
| mod(30!+1,31) | 0 | 0 |
| mod(10^{72}-1,7) | 0 | 0 |
| mod(10^{71}+5,3) | 0 | 0 |
| intdiv(2^{300},999999937) | 2.0370361046677606803...986823e+81 | same |
| intdiv(10^{100}+1,3) | 3.333...333e+99 | same |

`mod(10^{72},7)` and `mod(10^{72}+1,7)` are right on master; the first is a power and read exactly, the second is computed past the line and becomes nmm.

## Task 2: sin, cos, tan (#260)

### Design

- As built: the trig rows keep master's `trig_from_tokens` (`eval/exact.cpp`), the RAD walk for a rational multiple of π, and then hand the argument to `angle_of`, which `∠`'s row takes as its token rule. `angle_of` looks at a power, a factorial or a long literal only (`int_row`, `long_literal`; a lone short number, letter or constant leaves first through `plain_operand`, `mod_rule`'s first exit, shared); any other row is the call's, a stray close paren the infix form hands over included (`sin 2 )` is master's `0.909…`). It evaluates the argument once, as the call would (`eval_element`), and answers with its value through `trig_from_value` and `apply`, the path master takes. Only a BigReal at or past $10^{72}$, where `apply` would answer nmm, has its tokens read again: a power or a factorial through gcd's `read_int_row`, a literal through `held_literal`. Read whole, the integer N is, in RAD, `wide_sin_cos(N)` (`calc_detail::trig_of` picks sin, cos or tan; `∠`, which has no trig function, takes `calc_detail::big_complex(cos, sin)`), and in DEG and GRAD the BigReal of N modulo the unit's turn (`exact_rest`, `powm` for a `HugePower`; `calc_detail::turn_of`, out of `trig.cpp`), which the BigReal kernel answers. A power that is no integer, a sum, a product, or a power past `kMaxIntBits` in RAD goes to `apply`, which answers nmm.
- First version, dropped (2026-12-11): reading every power and factorial argument from its tokens before evaluating it. Below the line and for a power that is no integer the reading was wasted and the call evaluated the argument again: `\sum_{n=1}^{1000} sin(n^{1/2})` was 4.80 ms against master's 4.25 in RAD and 3.74 against 2.83 in DEG (findings).
- A `Value` read from a negative row (`-(2.5^{3})`, a power with no integer base) is negated before it goes on: the reader drops the `-` today because gcd reads the magnitude.
- A BigReal argument, the kernel (`Calculator::sin`, `cos`, `tan`, `polar` of `const BigReal &`, `calc/trig.cpp`), as built in commit 14f579c:
  - DEG and GRAD first reduce modulo 360 or 400 in BigReal with mod's exact remainder (`calc_detail::trunc_div`; Boost's `fmod` rounds the quotient of `10^{60}` by 360), a `reduce_turn` overload beside the double one; an argument below a turn skips it. It costs DEG `sin(10^{20}+1)` 1.7 us (16.0 against 14.3, Release) and gives it 50 right digits where master had about 30.
  - In radians, from $1/\varepsilon$ ($10^{49}$ for BigReal, `past_boost_line`; Boost's own line is $\pi/2 \cdot 1/\varepsilon$, about $1.57 \cdot 10^{49}$) `calc_detail::wide_sin_cos` (commit fbae8ae): the magnitude reduced modulo `half_pi` in a `cpp_bin_float` of 512, 4096 or `kMaxIntBits + 256` bits (measured 12, about 40 and about 300 us a reduction), the rest's sine and cosine in BigReal, the quadrant through `from_quadrant`. Below it Boost as today.
  - tan in DEG and GRAD: a reduced argument at an odd quarter turn is a Math error, through `at_tan_pole`, the double arm's test made a template both arms call. Today `tan(10^{20}+170)` in DEG, a quarter turn, is `5.9e54`; `tan(9.0e1)` is the Math error.
  - `∠` (`Calculator::polar(const BigReal &, AngleUnit)`, `trig.cpp:265`) takes the same step once for its cosine and sine: `∠(10^{60})` is `1` today.
  - No line: a BigReal at or past $10^{72}$ never reaches the kernel from an expression, since `apply`'s trait (Task 1) answers it first.

### Cases

Expected: python-flint at 500 to 800 digits (`scripts/probe ref`), the nearest double; within 1 ulp is right. Twenty digits where master is right, as `format_result` shows a BigReal. RAD unless the row says otherwise.

| Case | Expected | master 2dcc808 |
|---|---|---|
| sin(10^{48}) | 0.27023835482417744312 | 0.27023835482417744312 |
| sin(15·10^{48}) | -0.82091767775907908168 | -0.82091767775907908168 |
| sin(16·10^{48}) | 0.944692846098718 | 0 |
| sin(10^{50}) | -0.7896724934293101 | 0 |
| cos(10^{50}) | -0.6135286082336635 | 1 |
| tan(10^{50}) | 1.2870997095029704 | 0 |
| sin(10^{50}+1) | -0.9429283912586987 | 0 |
| sin(2^{170}) | 0.996177670040572 | 0 |
| sin(10^{60}) | 0.8303897652193427 | 0 |
| cos(10^{60}) | -0.5571829482485667 | 1 |
| tan(10^{60}) | -1.4903359261613562 | 0 |
| sin(-10^{60}) | -0.8303897652193427 | 0 |
| sin(10^{60}/7) | 0.9343477830937441 | 0 |
| sin(3·10^{80}) | nmm | 0 |
| sin(10^{75}) | 0.989151225168429 | 0 |
| tan(10^{75}) | 6.733462483624116 | 0 |
| cos(2^{300}) | 0.21203293355789096 | 1 |
| sin(100!) | -0.17160643349242555 | 0 |
| sin(10^{400}) | -0.9985382319830978 | 0 |
| sin(-(10^{400})) | 0.9985382319830978 | 0 |
| cos(10^{400}) | -0.054049970102390585 | 1 |
| sin((-10)^{401}) | -0.5147904595528803 | 0 |
| sin(1e400) | -0.9985382319830978 | 0 |
| sin(360·2e0^{250}), DEG | 0 | 0 |
| sin(360·2e0^{100}), DEG | 0 | 0.34202014332566873304 |
| sin(10000000000000000000000000000000000000000000000000000000000000000000000000000000000001) | nmm | 0 |
| sin(10^{100}+1) | nmm | 0 |
| sin(10^{1000000}) | nmm | 0 |
| sin(3^{40}) | -0.60798103853538672651 | -0.60798103853538672651 |
| sin(10^{50}), DEG | -0.98480775301220805937 | -0.98480775301220805937 |
| sin(10^{60}), DEG | -0.984807753012208 | 0 |
| sin(10^{60}+90), DEG | 0.17364817766693036 | 0 |
| sin(10^{400}), DEG | -0.984807753012208 | 0 |
| cos(10^{400}), DEG | 0.17364817766693036 | 1 |
| sin(10^{100}+1), DEG | nmm | 0 |
| sin(10^{60}+100), GRAD | 1 | 0 |
| tan(10^{20}+170), DEG | Math error | 5928564638774606663858960926322797160876457690865999294.14 |
| ∠(10^{60}) | -0.5571829482485667+0.8303897652193427i | 1 |
| ∠(10^{400}) | -0.054049970102390581728-0.99853823198309772292i | 1 |
| ∠(10^{60}), DEG | 0.17364817766693036-0.984807753012208i | 1 |
| ∠(3·10^{80}) | nmm | 1 |

`sin(10^{60}/7)`: BigReal holds `142857...857.1428571428571428`, whose sine is `0.93434778309374409596` against the exact `0.93434778309374411632`, the same double.

## Performance

The ordinary call pays nothing new: a dividend or an argument that is no power or factorial is told apart by its token shape alone, gcd's reader keeps master's path, and the kernels add one comparison. Timings are read on Release builds of both trees (`make native-build NATIVE_BUILD_TYPE=Release`; the default Debug build magnifies a call 15 to 25 times, findings), and two Release builds differ by 2 to 3 % on a path neither touches.

Measured on the branch against master 2dcc808, Release, ns (2026-12-10):

- Unchanged within noise: `2+3`, `sin(2)`, `tan(2.5)`, `cos(2.5)`, `sin(10^{40})`, `tan(10^{40})`, DEG `tan(45.5)`, gcd of a power or a factorial (`gcd(2^{5},12)` 563 against 554).
- `mod(30,7)` 286 against 278, the rule's first exit; 20 ns more without it. A literal dividend with an exponent, `mod(92e0,3)`, 392 against 372: the rule reads it once with the call's own `eval_element`.
- Faster: `mod(2^{5},7)` 632 against 683, `mod(2^{70},7)` 2432 against 5159, `mod(2^{300},7)` 910 against 5349 (and right), `mod(10^{1000000},7)` 1024 against 4258.
- Slower, with the reason: `sin(10^{60})` 25.7 us against 5.7 (master's is 0, the wide reduction is the answer); DEG `sin(10^{20}+1)` 16.8 us against 15.1 (the turn reduction, 50 right digits for about 30); `mod(9e400,3e400)` 3.6 us against 1.8 (the divisor literal is read twice and the remainder is exact; master's `0` is right because the quotient is a small integer).

Left for Task 7: the iterated bodies (`\sum_{n=1}^{1000} sin(n^{2})`, `\sum_{n=1}^{1000} sin(n^{1/2})`, `\sum_{n=1}^{1000} mod(n!,7)`, RAD and DEG, `--time 20`) once the trig token rules exist, and `make py-benchmark`.

## Tests

- End to end rows in `tests/py/e2e/test_eval_e2e.py`, one per case above, with the exact type and value (`Rational` for an exact remainder) or the error; a BigReal past 16 digits is read with `calc_native.decimal_text`, since `str` shows 16.
- Native rows: the `apply` line in `src/native/tests/unit/test_eval.cpp`; the BigReal trig and `polar` kernels in each unit across $1/\varepsilon$ in `test_trig.cpp`; `wide_sin_cos` at each width of the ladder, the `cpp_int` and the BigReal overloads in tables of their own. Every native row through `test_detail::with_case`.
- The red rows are taken at small sizes; `sin(10^{4900})`-class rows run only once the reduction exists (subagents.md, the red phase hanging).

## Done when

- Every row above gives its Expected on the branch, the e2e and native rows green.
- The Performance rows below the line within noise of master.
- #291's and #260's bodies and #291's title say what the branch does, and #275 lists the nmm rows as mode work; each edit shown to the human agent first.

## Left to the builder

- The `cpp_bin_float` widths and where a width switches, by measurement.
- Whether the DEG and GRAD token reading lives in `trig_from_tokens` or in a rule beside it.
