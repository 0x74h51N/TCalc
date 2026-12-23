# A whole number past int64 is a big integer

Issue #352. Milestone: the issue has none; 22 (First release) is proposed, the human agent decides. Branch: not chosen yet. Measured on 2026-12-21 on master ed970c5 with `scripts/probe eval --only eval`, `probe layers`, `probe ref`, `probe grade` and `scripts/native_probe apply`, `kernel` and `promote`; the runs are in [big-integer.md](../findings/big-integer.md).

## Why

A whole number stops being an integer in three places:

- The literal. The exponent branch of `literal_value` (`eval/literal.cpp`) goes to `short_double` without the `exact_rational` read the dotted branch makes: `1e16` is `float 1e+16`, `1.0e16` is `Rational 10000000000000000/1`.
- A result past int64. An exact op that overflows int64 is retried in BigReal (`retry_arm_of`, or `exact_retry_of` for mul and div, `parser/pub/ops.hpp`), and an integer built in `cpp_int` past int64 becomes a BigReal (`item_of`, `calc/internal/helpers.hpp:627`). BigReal keeps about 78 digits: `100!` has 158. `2^{62}` fits int64 and is a BigReal too, since `rational_pow_overflows` bounds a power at `kInt64SafeBits = 62`.
- The iterated limits. `require_integer` (`eval/eval.cpp:894`) returns an int64, so `\sum_{n=1}^{1e16} n` and `\sum_{n=1}^{10000000000000000000} n` are `Sum limits must be whole numbers.`

## Goals

- A whole number that does not fit int64 is a `BigInt`, `boost::multiprecision::cpp_int`, a new arm of `tcalc::Value` and of `CollectionItem`, up to the integer bound below.
- A `BigInt` that fits int64 never leaves an op: it is an `int`. Where the int64 arm gives a whole result today (a `Rational n/1` from an exact op, the TODO in `coerce`), it still does.
- A literal with no decimal point and no negative exponent is an integer: `1e16` is `10000000000000000`, `1e20` a `BigInt`. `1.5e3` and `1e-1` stay what they are today.
- An op with an exact arm whose result on integers is an integer has a `BigInt` overload, and keeps every digit: `100!`, `2^{64}`, `100!/3`, `√((100!)^{2})`.
- sin, cos, tan and `∠` of a `BigInt` read its exact value: `sin(2^{150}·2^{150})` is what `sin(2^{300})` is on master.
- An op with no `BigInt` overload lifts the `BigInt` to BigReal, as a whole BigReal reaches it today: `ln(2^{64})`, `exp(1e20)`.
- A sum's or a product's limit is a `BigInt` too; every closed form takes a limit of any size.

## Non-goals

- A big rational arm. A `BigInt` next to a fraction, and a quotient, root or logarithm that is not an integer, go to BigReal, as on master: `100!/101` and `3^{40}·(1/3)` are BigReals.
- The digits a non-integer result loses past BigReal's. `100!` is a `BigInt` and `100!/101` a BigReal; what that BigReal loses is #275's, through a wider real (`WideReal`), not this work's.
- An integer past the bound. It takes master's path: `10^{5000}` and `1e5000` are `BigReal 1e+5000` with no delay, as today.

## Decisions (human agent)

- (2026-12-17) A literal with no decimal point and no negative exponent is read as the integer its digits write: int64 when it fits, else a big integer. A point (`1.5e3`) or a negative exponent (`1e-1`) keeps it a decimal, except a whole value past int64 (decision below).
- (2026-12-17) With a closed form, a sum's limit is not bounded by int64; it runs until its result overflows.
- (2026-12-21) #352 is a bug. The big integer is a new arm of `Value` and `CollectionItem`, not a BigReal. The value decides it (`std::from_chars` out of range), not the length of the text.
- (2026-12-21) Only the ops with an exact arm whose result on integers is an integer get a `BigInt` overload; every other op gets the `BigInt` lifted to BigReal by `coerce`.
- (2026-12-21) Each op of the RPN walk does its own promotion. When a `BigInt` op's exact result is not an integer, the existing retry lifts that op's operands to BigReal; the op before it is not run again (`100!/101`).
- (2026-12-21) div, percent and recip give a `BigInt` when the quotient is whole.
- (2026-12-21) The checks that exist only because no arm holds a whole number past int64 are removed, each when a run shows it unreachable.
- (2026-12-21) The value in native is always the whole integer. The visible result line shows it with the `RESULT_DIGITS` limit (20, `ui/controller/utils.py:42`, PR #284), in the `group=True` formatter only; MR and `=` write every digit, with no limit. The trailing zeros are written as an exponent (`100!` is `93326215443944152681699238856266700490715968264381621468592963895217599993229915608941463976156518286253697920827223758251185210916864e24`), and no digit is rounded. When #128's setting comes, it offers integers out of the limit, or another limit.
- (2026-12-21) Nothing in this work goes into the multiprecision mode's on side (#275).
- (2026-12-21) A non-integer result that loses digits past BigReal's is the multiprecision mode's (#275, `WideReal`), not this work's.
- (2026-12-21) The int64 bound gives no error and brings no exact check: it only switches an integer between the int64 arm and `BigInt`, where the literal already reads it. The integer limits made while no arm held a big integer are not right with one.
- (2026-12-21) A case where a `BigInt` overload gives the exact result, with no added check or code that costs time, leaves #275's mode on list; the human agent tries the cases in other calculators first.
- (2026-12-21, replaced 2026-12-22) A brute loop (no closed form) whose limit is past int64 runs in BigReal; past BigReal it is left to #275's mode on. Replaced: a BigReal counter gave `\sum_{n=10^{71}}^{10^{71}} mod(n,7)` as `-2` (BigReal's mod snaps at 62 digits), so the counter is a `BigInt` and no 10^72 rule is left.
- (2026-12-21) Trig of a `BigInt` reads its exact value through the reduction `angle_of` already makes: in degrees and grads the whole turns come off in `cpp_int`, in radians `wide_sin_cos`. Trig of a computed integer past $10^{72}$ leaves #275's mode on list.
- (2026-12-21) A `BigInt` holds at most `kMaxIntBits` bits (16384, about 4932 digits), which is enough; no case needs more. Past it an integer takes master's path, with no delay: building every digit of `10^{10000000}` takes 2.7 s, where master's BigReal takes 18 µs (findings).
- (2026-12-21) Every closed form takes `BigInt` limits.
- (2026-12-21) In an op with a `BigInt` arm and no Rational arm (trunc, floor, ceil, sin, cos, tan, `∠`), an int64 past $2^{53}$ takes the `BigInt` arm, never a double: the cast gave `sin(4611686018427387905)` as `-0.7029224436192089` for `-0.9783007418544186`. An int64 a double holds stays as today (`floor(5)` is `float 5.0`, `sin(5)` a float), and a double the user wrote never becomes a `BigInt` (#240).
- (2026-12-21) A literal with a point whose value is whole past int64 is a `BigInt` (`1.5e19`): master's double there is refused as a sum limit, while `1.5e3`, a Rational, is taken. Within int64 a point keeps master's Rational.
- (2026-12-21) A test row whose expected value is not mathematically right is corrected against python-flint; a result that is really wrong is a bug found and fixed in its task. A row whose value holds and whose type changed (a whole result now an int64, a `Rational` or a `BigInt`) takes the new type.
- (2026-12-21) A whole operand is a `BigInt` first and a BigReal only past `kMaxIntBits` (`promote_big` skips its lift for an op with a `BigInt` arm and whole operands). A product past the bound keeps the leading digits of the exact product (`to_big`), not master's rounded value.
- (2026-12-21) #240 stays for a scalar: an integer past $2^{53}$ next to a double the user wrote stays that double (`9007199254740993+1e-1`). A list or an int64 reduction has no written double to keep: an int64 item past $2^{53}$ beside a double or complex item joins the wide arm, and an int64 mean or median whose sum a double rounds is read in BigReal (#322's rows).
- (2026-12-22) A test row that used a big literal as a user-written double (`1e300`, `1e1`, `93e0`) takes the literal's exact type: a user can no longer type such a double, and the double kernels keep their native rows. #240's pins are written with a double the user can still type (`1e-1`) in a table that checks the type.
- (2026-12-22) No branch, ternary or condition goes in without a test that goes red without it; one kept only for speed is removed. Each branch the literal and the factorial added was removed alone and the tests run.
- (2026-12-22) The `BigInt` bound has one source, `kMaxIntBits`: no second constant derives it (the literal reads `power_within_int_bound`).
- (2026-12-22) A factorial stays exact. The product tree that keeps it fast belongs in this work, since the `BigInt` factorial is what made it slow. Accepted against master: `100!` +21% (master reads a table value rounded to BigReal's digits), `3400!` +79% (the `BigInt` attempt before BigReal), the `1e20` literal 161 ns against 26 ns (an exact integer against a double).
- (2026-12-22) Out of this work: an integer is never a `Rational` (#357), and Rational arithmetic runs in int64 with an overflow to BigReal (#358).
- (2026-12-22) A closed form is never declined for the size of its limits: one that exists is exact past $2^{53}$ too, and a body with no closed form stays brute until one is written. `trig_sum` reads its argument as a polynomial (as `periodic_arg` does); a rational slope makes every angle exact through `apply`, a slope known only as a double (`sin(√(2)·n)`) is `needs multiprecision mode` past int64. The cost against master (`\sum_{n=1}^{100} sin(n)` 1.00 to 3.82 µs) is accepted: a gain under 1 ms is no reason for a branch.
- (2026-12-22) The geometric closed form's `inf - inf` nan (#360) and the brute loop at an upper limit of int64's largest value (#359, low priority) are their own issues.

## Root and log of a BigInt

The human agent left this to a measurement (2026-12-21). Lifting a `BigInt` to BigReal is measured by typing the exact integer, which is read as `BigReal(text)` (findings).

- Root: every whole root is whole in BigReal while the root itself fits BigReal's digits (`√(2^{64})`, `√(4^{200})`, `√` of the 101 digits of `(10^{50}+1)²`, `³√(2^{300})`). Past them it is rounded: `√((100!)^{2})` has 78 digits of `100!`'s 158. The result is a BigReal where the int64 arm gives a Rational (`³√(2^{60})` is `Rational 1048576/1`).
- Log: base 10 and base 3 are not whole in BigReal: `log(10^{20})` is `20.000000000000000000000000000000000000000000000000655627355057165198079361`, `log_{3}(3^{100}·3)` `100.999999999999999999999999999999999999999999999999174288516043724426912656`, and `(log(10^{20}))!` carries it on. The int64 arm is exact (`log(10^{16}·10)` is `Rational 17/1`), and the double literal is exact today (`log(1e20)` is `20.0`): with `1e20` a `BigInt` lifted to BigReal, `log(1e20)` would take the noisy row.
- Both are exact results, which #275 keeps exact in both modes (*an exact result stays exact in both*); neither is a mode on task.

Decision: a `BigInt` gets an exact root (sqrt, cbrt, root at an integer degree, and a power at an exponent `1/q`) and an exact log when the result is an integer; otherwise the retry lifts to BigReal. The existing helpers do both on `cpp_int`: `exact_int_root` (`calc/internal/helpers.hpp:384`, `integer_root_floor` checked by `pow`) and `exact_int_log` / `exact_rational_log`. A non-integer log stays as the int64 arm has it (`log_{4}(8)` is `float 1.5`). ln of a `BigInt` is never an integer and has no overload.

## Design

### The arm

- `using BigInt = boost::multiprecision::cpp_int` goes into `types.hpp`, beside `BigReal`, `Complex` and `BigComplex`, since `collection.hpp` sees only `types.hpp`; `number_theory.cpp`, `closed_forms.cpp` and `exact.cpp` declare it today each on its own. `kMaxIntBits` moves beside it from `calc/internal/helpers.hpp:568`.
- `Arm::BigInt`, a `Value` alternative and a `CollectionItem` alternative; the `kArmIs` asserts and every `std::visit` over `Value` or `CollectionItem` get its arm (`value.hpp`, `eval.cpp`, `exact.cpp`, `closed_forms.cpp`, `collection.cpp`, `statistic.cpp`, `parser.cpp`, `parser.hpp`, `ops.hpp`, `helpers.hpp`, `bind_collection.cpp`, `bind_parser.cpp`).
- The narrowing: `to_value(const BigInt &)` (`value.hpp`) gives the int64 arm when the integer fits, a `BigInt` within the bound, and past it the BigReal master would hold. Every `BigInt` kernel returns through it, so a `BigInt` that fits int64 never leaves an op. `item_of` keeps its own job, the integer of a gcd or lcm fold: the int64 arm, a `BigInt` within the bound (a BigReal today), and `needs multiprecision mode` past it, as today.
- `to_big(const BigInt &)` (`value.hpp`) takes `rounded_big`'s body (`calc/number_theory.cpp:64`, the leading 100 digits as text), signed; `rounded_big`'s callers call it. `lift_to_big`, `to_big_complex` and `lift_to_big_complex` read a `BigInt` through it.

### The bound

`kMaxIntBits` (16384 bits) was set while a big integer had no arm, as the cost of a gcd or lcm fold. It stays, as the bound of the `BigInt` arm (decision above): an integer of at most `kMaxIntBits` bits above its sign bit, which is `item_of`'s `int_limit()` today ($2^{16385}$). One predicate reads it, `past_int_bound(const BigInt &)`, and `int_limit()` goes into it.

- An op whose result would pass the bound refuses before it builds the result, where the size is known from the operands: pow and pow10 (the result's bits from the base's and the exponent), fact and gamma (`factorial_within`'s product tree, `calc/internal/helpers.hpp`: halves multiplied pairwise, each part read against the bound, so a part past it stops the rest), choose and permute (master's BigReal result, which they compute today, `calc/combinatorics.cpp:96`). The refusal is a `CalculatorError`, and `apply`'s retry lifts the operands to BigReal, master's arm.
- An op whose result is at most twice the size of its operands (add, sub, mul, the reducers) builds it, and `to_value` holds it as master would past the bound.
- The trig reduction holds every `BigInt` whole as it is: `Wide<kWideBits>` is a `cpp_bin_float` of `kMaxIntBits + kTrigFractionBits` bits (`calc/trig.cpp:511`, `:515`), and the widest `BigInt` has `kMaxIntBits + 1`.
- `HugePower` (`eval/exact.cpp`), which reads `m^e` modulo a number without building it (`mod(10^{1000000},7)`), stays as it is.

### The literal

How `literal_value` (`eval/literal.cpp`) reads on master:

- `read_int` reads the leading digits into an int64 with `std::from_chars`; out of range, `whole_fits` is false.
- Digits alone: the int64, or `BigReal(text)` when they do not fit.
- A point: `read_dotted_decimal` and `exact_rational`, a Rational when `coeff · 10^power` fits int64 (`kInt64PowersOfTen`, an `__int128` product).
- An exponent: `read_clamped_exponent`, then `short_double` (Clinger) or `real_double_or_big`, never `exact_rational`; this is where `1e16` becomes a double.
- The limits on the way are double's and BigReal's: `kExponentClamp` ($2\times$ BigReal's `max_exponent10`, so a digit count added to it cannot overflow), `big_in_range` (`Undefined` past BigReal's `max_exponent10`, `0.0` below its `min_exponent10`, #333), the digit counts against a double's shortest decimal (`real_double_or_big`).

The integer path, for a text with no point and no negative exponent, and for a point whose value is whole past int64 (`1.5e19`, `10000000000000000000.0`):

- The int64 arm when the value fits, by the reads above: `read_int`'s `from_chars` for digits alone, the `__int128` bound `exact_rational` already makes on `coeff · 10^power` for an exponent. The int64 bound only switches the arm; it never gives an error.
- Otherwise a `BigInt`, built from what those reads hold: the digits, as `cpp_int`, times $10^{power}$ in `cpp_int`, the digits past int64 included (`93326…864e24` reads back as `100!`). The value is exact as built, so nothing checks it again.
- A literal whose power of ten passes the bound by `power_within_int_bound`'s estimate (`calc/internal/helpers.hpp`, from `kMaxIntBits`) is never built and takes master's path (`1e5000000000`); one past the bound once built (`1e5000`) takes it too (`BigReal 1e+5000`). The rest is built and returned through `to_value`, which gives the int64 arm, the `BigInt`, or past the bound the BigReal master holds. `kExponentClamp`, `big_in_range` and the double digit counts stay on the decimal path (a point or a negative exponent).
- An imaginary literal of a `BigInt` (`1e20i`) lifts to BigComplex, as an int64 past $2^{53}$ does (`lift_imaginary`).

### Promotion

- `coerce`: an int64 or a whole Rational past $2^{53}$ (`past_exact_int`) meeting an op with a `BigInt` arm and no Rational arm lifts to `BigInt`, where the cast to double would drop its digits (`trunc(4611686018427387905)`, `sin(4611686018427387905)`).
- `coerce`: a `BigInt` meeting an op with a `BigInt` arm, beside int64 operands, Rationals of denominator 1 or other `BigInt`s, lifts them all to `BigInt`. Anything else (a fraction, a double, a BigReal, a complex, or an op with no `BigInt` arm) lifts the `BigInt` to BigReal first, and the ladder master runs for a whole BigReal goes on from there (`2^{64}+1e-1` is `BigReal 18446744073709551616.1`, `2^{64}+i` a BigComplex).
- Overflow of the exact arm: each op's row says where its refused exact kernel retries (`RetryArmRule`, `parser/pub/ops.hpp`). It names `Arm::BigInt` when every operand is whole, and what it names today otherwise:
  - `retry_in_big` (add, sub, negate, percent, sqr, cube, intdiv, mod): `BigInt`, else BigReal.
  - `power_retry_arm` (pow, pow10, fact, gamma): `BigInt` when the base and the exponent are whole, BigReal when only the exponent is, double otherwise. `2^{-64}` retries in `BigInt`, whose pow refuses a negative exponent, and lands in BigReal as on master.
  - mul and div have no retry arm today and go to `exact_retry` (`exact_product`, `exact_quotient`); they get a rule that names `BigInt` for whole operands and the existing path for the rest.
- A `BigInt` kernel that refuses (a quotient, root or log that is not whole, a result past the bound) is retried with its operands lifted to BigReal. `apply`'s catch has one branch for both ways in: a `BigInt` that arrived, and a `BigInt` the retry made.
- The `ReadsLowDigits` line (`eval/eval.cpp:505`) reads a `BigInt` past $10^{72}$ as it reads a BigReal, when `coerce` lifts it to BigReal beside a double: `mod(2^{150}·2^{150},100e-1)` stays `needs multiprecision mode`, as on master. A `BigInt` that keeps its arm (`mod(2^{150}·2^{150},7)`, and `mod(2^{150}·2^{150},1e1)` since `1e1` is the integer 10) is not read by it.

### Ops with a BigInt overload

From the issue and the decisions above; `Calculator` gets each overload, and `kernel_arms` (`parser/pub/ops.hpp`) probes `BigInt` like the other class arms (no implicit conversion leaves `cpp_int`, findings), so a row needs no flag.

- add, sub, mul, div (a whole quotient). Negate is `sub(0, a)`, percent `div(a, 100)`, sqr and cube `pow(a, 2)` and `pow(a, 3)`, recip `pow(a, -1)`: they follow.
- pow at a whole exponent, refusing a negative one unless the base is $\pm1$, and a base of $0$ or $\pm1$ at any exponent (`1^{10^{30}}`).
- intdiv and mod, with the Rational arm's signs.
- trunc, floor and ceil: the `BigInt` itself. They have no exact arm, so an int64 a double holds stays what it is today (`floor(5)` is `float 5.0`); one past $2^{53}$ takes the `BigInt` arm (Promotion).
- fact and gamma at an integer; choose and permute of int64 operands, which return the `BigInt` within the bound and master's BigReal past it.
- sqrt, cbrt, root at an integer degree, log: a whole result.
- sin, cos, tan and `∠`: a BigReal and a BigComplex from the exact value (decision above).

### Exact paths that read a BigReal today

A `BigInt` takes the place of a whole BigReal in each:

- `Trait::ExactFraction` (`eval/eval.cpp:487`): a fraction beside a `BigInt` goes to `exact_retry`, as beside a BigReal, and `num_den` (`parser/internal/helpers.hpp:50`) reads a `BigInt` as `{to_big(n), 1}`. `3^{40}·(1/3)` stays `BigReal 4052555153018976267`.
- The real-first root rewrite in `apply` (`eval/eval.cpp:450`): a `BigInt` base takes the root first, as a BigReal base does, so `(2^{64})^{1/2}` is the `BigInt` root, `4294967296`.
- The #263 branch (`eval/eval.cpp:434`): a whole root raises in `BigInt` through `apply`, so `8^{100/3}` is the `BigInt` `2^{100}`; a fractional root keeps master's BigReal power.
- `whole_operand(const BigInt &)` (`calc/number_theory.cpp`), the magnitude, so `int_operand` reads a `BigInt` for gcd, lcm and `fold_rule`.
- `mod_rule`'s bridge of an integer below $10^{72}$ (`eval/exact.cpp:596`) is `to_value(n)`, which narrows: `mod(2^{5},100e-1)` stays `float 2.0`, and `mod(2^{5},1e1)` is `Rational 2/1`, as `mod(32,10)` is.
- `value_from_big_rational` (`eval/closed_forms.cpp:161`) gives a whole value through `to_value`.
- `angle_of` (`eval/exact.cpp:617`) needs no change: a `BigInt` value skips its BigReal block (`std::get_if<BigReal>`) and `trig_from_value` (`to_rational` has none), and reaches `apply` (`:650`), where the `BigInt` trig overload takes it.

### Collections

- `ScalarArm::BigInt`: `compute_target_arm` (`collection/collection.cpp:17`) picks it for int64 and `BigInt` items, BigReal beside a double or a BigReal, BigComplex beside a complex; `promote_item` lifts an int64 into it and a `BigInt` out of it.
- sum and prod of int64 items that overflow give the `BigInt` (`calc/statistic.cpp:261`, `:288`, a BigReal today); sum, prod, min and max of `BigInt` items stay `BigInt`; median gives the middle item, or the mean of the two middle ones, a `BigInt` when it is whole and a BigReal when not (`median(2^{64},1)` is `BigReal 9223372036854775808.5`); mean, variance and stddev lift to BigReal.
- gcd and lcm read `BigInt` items through `whole_operand`.

### Iterated limits

- `require_integer` returns a `BigInt`; a whole BigReal is read as on master (`whole_int64`).
- `try_closed_form` and every closed form under it take the limits as `BigInt` (`faulhaber_sum`, `geometric_sum_exact`, `geometric_sum_real`, `periodic_reduced`, `periodic_trig_sum`, `trig_sum`, the product forms). The arithmetic is in `CppRat` already; a guard that reads a limit's size reads the `BigInt`.
- A brute loop counts in `BigInt`, exactly at any size. An int64 counter within int64 gave no measured gain and no test told the two apart, so it went.

### Python and the display

- The binding: a `BigInt` class in `calc_native`, as `BigReal` is (`int` in Python only for the int64 arm, `docs/rules/ai/code.md`), in a new file `bind_bigint.cpp` beside `bind_bigreal.cpp`, one file per type, registered before the types that use it. `str` gives every digit. `decimal_text` gets a `BigInt` overload.
- `format_result`: `group=True` gives `decimal_text(value, RESULT_DIGITS)`, as every exact value; `group=False` (MR, `=`) gives `integer_text(value)`, a new native function, every digit with the trailing zeros as an exponent (cut by `detail::mantissa_to_last_nonzero`, `value.hpp`). It reads back through the literal as the same `BigInt`.
- `CalcValue` (`src/tcalc/core/utils.py`) is written by hand; it gets `calc_native.BigInt`. The stubs are generated.

### The probe

`scripts/native_probe` reads an operand by kind (`src/native/tools/probe/frame.hpp:212`); it gets a `bigint:` kind and writes a `BigInt` result as `BigInt`, documented in `docs/probe.md`.

### Dead code after the arm

Decision (human agent, 2026-12-21): a candidate is removed only when a test run shows it dead. The lists below come from reading the code before the arm exists; none of them has been run.

Unreachable: no input reaches it once the arm is in.

- `long_literal` and `held_literal` (`eval/exact.cpp:500`, `:510`), which read a literal past $10^{72}$ again from its text: a literal with no point is a `BigInt`. A dotted whole literal (`9.0e400`) is still a BigReal and may still reach them.
- `whole_of` (`calc/number_theory.cpp:120`), `coerce`'s whole BigReal read as an int64 (`eval/eval.cpp:356`), `require_integer`'s BigReal path (`eval/eval.cpp:895`): a whole BigReal still comes out of a BigReal op (`floor(10^{20}·1e-1)` is `BigReal 1e+19` on master), so these may stay live. choose and permute keep their int64 arm, so `coerce`'s `arms == arm_bit(Arm::Int64)` still matches them.
- The literal (`eval/literal.cpp`) changes lines rather than leaving dead ones: `BigReal(text)` for digits past int64 becomes the `BigInt`; `short_double`, `real_double_or_big`, `big_in_range` and the exponent clamp stay on the decimal path (`1.5e20`, power 19 past `exact_rational`'s 18, still reaches `short_double`).

The run: a temporary throw in the candidate (throwaway, never committed), then `make native-test`, the e2e files, and the inputs that reached it on master (the #291, #260 and #247 rows of the tests and findings). A green suite alone shows only that no test reaches it, not that no input does.

Redundant: still reached, but the `BigInt` path gives the same result.

- `int_row`, `read_int_row`, `power_arg` and `exact_factorial` (`eval/exact.cpp:291` to `:420`) as gcd, lcm, mod and trig use them: they read `2^{300}` or `100!` from the tokens, which the `BigInt` arm now evaluates exactly. The rule runs first, so a run never shows them unreachable.
- `HugePower` stays: it reads `m^e` modulo a number without building it (`mod(10^{1000000},7)`), past the bound.

The run: the rule off (it returns `nullopt`), the same tests give the same values, then the gcd, lcm, mod and trig benchmarks against master. The direct `cpp_int` read is gcd's fast path: a line drawn in it made gcd 2.9 to 3.7 times slower ([mod-trig spec](2026-12-10-mod-trig-past-bigreal-design.md), decisions), so a value that stays right but runs slower keeps the rule.

## Next to the multiprecision mode (#275)

- Exact roots and logs, and every whole result above, are exact results: #275 keeps them exact in both modes.
- A `BigInt` beside a double or a fraction goes to BigReal, as a whole BigReal does on master; an int64 past $2^{53}$ beside a double stays the double (#240), unchanged.
- A non-integer result past BigReal's digits (`100!/101`) is #275's (Non-goals).
- #275's mode on list has *an integer from 10^72, which BigReal may hold rounded: gcd, lcm, mod and intdiv of it, and an operand rounded before a division (3^{200}/3^{199})*, and trig of an angle computed past $10^{72}$. With the arm, such an integer reaches the op as a `BigInt`, not a BigReal, and every check that refuses it today reads a BigReal: mod's and trig's line in `apply` (`ReadsLowDigits`, `std::get_if<BigReal>`, `eval/eval.cpp:505`), gcd's `whole_operand(const BigReal &)` (`past_exact_digits`, `calc/number_theory.cpp:151`), which `fold_rule` reaches through `int_operand` for an argument it evaluates. The `BigInt` overloads answer; nothing is added to tell it apart.
- Decision (human agent, 2026-12-21): the rows below need no multiprecision mode; other calculators answer them exactly, and TCalc does with the `BigInt` arm. They are #352's cases and leave #275's list; the GitHub edit of #275 is shown before it is made.

| Input | master ed970c5 | Expected |
|---|---|---|
| mod(3^{200}·3,7) | needs multiprecision mode | int 6 |
| mod(100!·7+3,7) | needs multiprecision mode | int 3 |
| mod(2^{150}·2^{150},999999937) | needs multiprecision mode | int 868378523, as mod(2^{300},999999937) on master |
| gcd(3^{100}·3^{100},6) | needs multiprecision mode | int 3 |
| intdiv(3^{200}·3,3) | BigReal 2.6561398887587476933878132203577962682923345265339449597457496173909249090130217e+95 | BigInt 265613988875874769338781322035779626829233452653394495974574961739092490901302182994384699044001 |
| 3^{200}/3^{199} | BigReal 3 | int 3 |
| sin(2^{150}·2^{150}), RAD | needs multiprecision mode | BigReal 0.977262521069356777174045133872490241729942002492817437137082677873957514, as sin(2^{300}) on master |
| sin(2^{150}·2^{150}), DEG | needs multiprecision mode | BigReal 0.69465837045899728665640629942268622991981352598618623378962368920012308595299452, as sin(2^{300}) on master |

## Cases

Expected: the exact value from `scripts/probe ref`, with its Python type. Rows in RAD, as `tests/py/e2e/test_eval_e2e.py` evaluates.

| Input | master ed970c5 | Expected |
|---|---|---|
| 1e16 | float 1e+16 | int 10000000000000000 |
| 1e16+1 | float 1e+16 | Rational 10000000000000001/1 |
| 1e20 | float 1e+20 | BigInt 100000000000000000000 |
| 1.5e19 | float 1.5e+19 | BigInt 15000000000000000000 |
| 10000000000000000000.0 | float 1e+19 | BigInt 10000000000000000000 |
| 10000000000000000000.5 | BigReal 10000000000000000000.5 | as master |
| floor(1e20) | float 1e+20 | BigInt 100000000000000000000 |
| 9223372036854775807+1 | BigReal 9223372036854775808 | BigInt 9223372036854775808 |
| sum(9223372036854775807,1) | BigReal 9223372036854775808 | BigInt 9223372036854775808 |
| 2^{62} | BigReal 4611686018427387904 | int 4611686018427387904 |
| 2^{64} | BigReal 18446744073709551616 | BigInt 18446744073709551616 |
| ⏨(19) | BigReal 1e+19 | BigInt 10000000000000000000 |
| nCr(100,50) | BigReal 100891344545564193334812497256 | BigInt 100891344545564193334812497256 |
| 100! | BigReal 9.33262154439441526816992388562667004907159682643816214685929638952175999932299e+157 | BigInt 93326215443944152681699238856266700490715968264381621468592963895217599993229915608941463976156518286253697920827223758251185210916864000000000000000000000000 |
| 123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890*10+1 | BigReal 1.2345678901234567890123456789012345678901234567890123456789012345678901234e+90 | BigInt 1234567890123456789012345678901234567890123456789012345678901234567890123456789012345678901 |
| 100!/3 | BigReal 3.11087384813147175605664129520889001635719894214605404895309879650725333310766e+157, rel 1.24e-78 | BigInt 31108738481314717560566412952088900163571989421460540489530987965072533331076638536313821325385506095417899306942407919417061736972288000000000000000000000000 |
| 100!/101 | BigReal 9.240219350885559671455370183788782226803561214295210046395342959922534652795e+155, rel 4.45e-78 | BigReal, as master; its loss against 9.24021935088555967145537018378878222680356121429521004639534295992253465279504114940014495e+155 is #275's |
| 3^{40}·(1/3) | BigReal 4052555153018976267 | BigReal 4052555153018976267, as master |
| √((100!)^{2}) | BigReal 9.33262154439441526816992388562667004907159682643816214685929638952175999932318e+157 | BigInt, the 158 digits of 100! |
| √(2^{64}) | BigReal 4294967296 | int 4294967296 |
| (2^{64})^{1/2} | BigReal 4294967296 | Rational 4294967296, as `(8)^{1/3}` is `Rational 2/1`: the root is the int64, raised to 1 in the Rational arm |
| 8^{100/3} | BigReal 1267650600228229401496703205376 | BigInt 1267650600228229401496703205376 |
| log(10^{20}) | BigReal 20.000000000000000000000000000000000000000000000000655627355057165198079361 | int 20 |
| log(1e20) | float 20.0 | int 20 |
| trunc(4611686018427387905) | float 4.611686018427388e+18 | int 4611686018427387905 |
| sin(4611686018427387905) | float -0.7029224436192089 | BigReal -0.97830074185441864170250693006314680622369361661492756404495938958101186381106713 |
| log_{3}(3^{100}·3) | BigReal 100.999999999999999999999999999999999999999999999999174288516043724426912656 | int 101 |
| (log(10^{20}))! | BigReal 2432902008176640000.0000000000000000000000000000049260634062132458698379523 | int 2432902008176640000 |
| sin(1e20) | float -0.6452512852657808 | BigReal -0.64525128526578084420581171131252300740690419668689711830311700652742747992128881, as sin(10^{20}) on master |
| 1e20+1e-1 | float 1e+20 | BigReal 100000000000000000000.1, as 2^{64}+1e-1 on master |
| mod(2^{5},1e1) | float 2.0 | Rational 2/1, as mod(32,10) |
| mod(2^{5},100e-1) | float 2.0 | float 2.0, as master |
| mod(2^{150}·2^{150},1e1) | needs multiprecision mode | int 6 |
| mod(2^{150}·2^{150},100e-1) | needs multiprecision mode | as master |
| mod(-2^{64},7) | BigReal -2 | int -2 |
| intdiv(-2^{64},3) | BigReal -6148914691236517205 | int -6148914691236517205 |
| -9223372036854775808 | BigReal -9223372036854775808 | int -9223372036854775808 |
| 2^{64}+i | BigComplex 18446744073709551616+i | as master |
| 1^{10^{30}} | BigReal 1 | int 1 |
| 2^{64}/0 | Math error | as master |
| \sum_{n=1}^{1e16} n | Sum limits must be whole numbers. | BigInt 50000000000000005000000000000000, as \sum_{n=1}^{10000000000000000} n |
| \sum_{n=1}^{10000000000000000000} n | Sum limits must be whole numbers. | BigInt 50000000000000000005000000000000000000 |
| \sum_{n=1}^{1.5e19} n | Sum limits must be whole numbers. | BigInt 112500000000000000007500000000000000000 |
| 10^{4000} | BigReal 1e+4000 | BigInt, 1 and 4000 zeros |
| 10^{5000} | BigReal 1e+5000 | BigReal 1e+5000, as master |
| 1e5000 | BigReal 1e+5000 | BigReal 1e+5000, as master |
| 1.5e3 | Rational 1500/1 | as master |
| 1e-1 | float 0.1 | as master |

## Tests

- The rows above, and the rows of *Next to the multiprecision mode* in RAD, go into the golden table of `tests/py/e2e/test_eval_e2e.py`, with the exact type and value: a `BigInt` row compares its whole text, not a part of it as a BigReal row does.
- The literal rows go into the native literal table (`src/native/tests/unit/test_eval.cpp`), the op rows into the typed tables of `src/native/tests/`, one row per op and arm (`test_detail::with_case`); the DEG trig row goes there.
- `format_result` gets a unit test per path (`group=True`, `group=False`) against a fake `BigInt`.

## Docs

- `docs/user-manual.md` (*50 digits*): a whole number past the 64-bit range is a big integer with every digit, up to about 4932 digits; the result line shows 20 of them, MR and `=` all of them.
- `docs/glossary.md` (*Multiprecision*): an integer past int64 is a big integer in both modes, not a BigReal.
- `docs/architecture.md`: the `BigInt` arm in the value types and the promotion ladder.
- `docs/probe.md`: the `bigint:` operand.
