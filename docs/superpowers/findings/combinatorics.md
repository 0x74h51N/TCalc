# Combinatorics

## 2026-11-16, master 026ef26: the nPr and nCr loops against a Gamma closed form (#248)

`permute` and `choose` (`calc/combinatorics.cpp`) loop once per unit of `b` (nPr) or of $r = \min(b, a-b)$ (nCr), with no deadline (#248). Measured with a scratch program linked to `libcalc_core.a` (Debug), against a `cpp_dec_float_100` run of the same loop as the reference; "digits" is $-\log_{10}$ of the relative error.

| Case | Loop | $\Gamma$ ratio (`tgamma`) | `exp` of `lgamma` difference |
|---|---|---|---|
| nPr(30,3) | 0.011 ms, exact | 0.26 ms, 67.9 | 0.56 ms, 48.1 |
| nPr(100,50) | 0.027 ms, 66.3 | 0.95 ms, 51.5 | 1.0 ms, 47.9 |
| nPr(1e18,3) | 0.003 ms, exact | `nan` ($\Gamma(a+1)$ overflows) | 1.1 ms, 46.0 |
| nPr(1000,1000) | 0.52 ms, 66.0 | 0.35 ms, 51.9 | 1.2 ms, 48.9 |
| nPr(1e6,1e6) | 516 ms, 66.5 | 0.47 ms, 49.9 | 1.1 ms, 43.6 |
| nCr(1000,500) | 2.0 ms, 66.5 | 1.2 ms, 50.1 | 1.3 ms, 47.1 |
| nCr(1e6,5e5) | 2030 ms, 61.2 | 1.4 ms, 49.9 | 1.4 ms, 45.2 |

- The loop costs about 0.5 µs per step for nPr and 4 µs for nCr (the division); the closed forms about 1 ms at any size.
- `tgamma` of a ratio fails once $\Gamma(a+1)$ passes BigReal's range (`max_exponent10` is $2.88 \times 10^{17}$), even when the result fits: nPr(1e18,3) is `nan`. The `lgamma` difference has no such limit and keeps 41 to 48 digits even at $a$ = INT64_MAX ($b$ = 2000 and 100000), where the two `lgamma` values are close and large.
- Rejected: both hand-built forms need a size threshold beside them (the loop for small $b$), and neither is exact on its own.
- A result past BigReal's range is shown as `inf` today: `Γ(9223372036854775807)` and `10^{10^{18}}` on the app's path.

## 2026-11-16, master 026ef26: Boost's own ratio functions (#248)

Boost 1.83 already has the closed forms, and they avoid the overflow by computing the ratio directly instead of two $\Gamma$ values. `falling_factorial` (`boost/math/special_functions/factorials.hpp`) reduces $a(a-1)\cdots(a-b+1)$ to `tgamma_delta_ratio(a + 1, -b)`, and `binomial_coefficient` (`binomial.hpp`) computes $\binom{n}{k}$ as $1 / (k \cdot B(k, n-k+1))$ for large $n$ and rounds to the nearest integer (`ceil(result - 0.5)`). Their own signatures take `unsigned` (32 bits), so they are called through `tgamma_delta_ratio` and `beta` with BigReal arguments. For a type with no Lanczos approximation (BigReal), `tgamma_delta_ratio` shifts both arguments up to where Stirling's series holds and scales back.

Same scratch program, nPr as `round(tgamma_delta_ratio(a + 1, -b))`, nCr as `round(1 / (k * beta(k, a - k + 1)))` with $k = \min(b, a-b)$:

| Case | Time | Digits |
|---|---|---|
| nPr(5,2), nPr(30,30), nPr(1e18,3) | 0.01 to 0.28 ms | exact |
| nPr(100,50) | 0.77 ms | 50.4 |
| nPr(1e6,1e6) | 0.34 ms | 50.3 |
| nPr(INT64_MAX,2000) | 0.23 ms | 45.3 |
| nCr(5,2), nCr(1e18,2) | 0.28 to 0.70 ms | exact |
| nCr(50,25), nCr(100,50) | 0.4 ms | exact (118 digits) |
| nCr(1e6,5e5) | 1.0 ms | 49.8 |
| nPr(1e11,1e11) | 0.49 ms | `3.74893e+1056570551815` |
| nCr(INT64_MAX, INT64_MAX/2) | 1.0 ms | `inf` |
| nPr(INT64_MAX, INT64_MAX) | | throws `std::overflow_error` (not a `CalculatorError`) |

One call per op, no size threshold, exact where the result is an integer BigReal can hold, about 50 digits past that, under 1.1 ms at any size.

With Boost's overflow policy `policy<overflow_error<ignore_error>>` on the call, `tgamma_delta_ratio` returns `inf` instead of throwing: `nPr(INT64_MAX, INT64_MAX)` and `nPr(INT64_MAX, INT64_MAX/2)` are `inf`, `nPr(30,30)` and `nPr(1e11,1e11)` unchanged.

## 2026-11-16, master 026ef26: exactness of the closed form against today's loop

Every pair $0 \le b \le a \le 175$ for nCr and $a \le 60$ for nPr, closed form `round(...)` against `Calculator::choose` / `permute`, compared with `==` on BigReal (scratch `comb_exact.cpp`):

- The closed form is an exact integer in every pair, nPr and nCr.
- Today's nCr loop is not: 14535 of 15576 results carry noise in the guard digits past the 50 shown (`res /= i`), so `choose(6,3) == 20` is false today. Printed at 60 digits the values agree.
- nPr agrees exactly up to `nPr(55,43)`; from `nPr(55,44)` (about $3 \times 10^{65}$, past 50 digits) the two differ in the guard digits only.
- The app shows 16 significant digits (`nPr(40,40)` is `8.159152832478977e+47`), so none of this is visible in a result.

## 2026-11-16, fix/combinatorics-closed-form 5a7053f: nCr's last digit from 48 digits up

Every $0 \le b \le a \le 400$ with an exact result of at most 50 digits (35262 pairs), `Calculator::choose` against Python's `math.comb` (scratch `ncr_dump.cpp`):

- 1132 are one unit off in the last digit: 4 of 48 digits, 418 of 49, 710 of 50. None up to 47 digits. `nCr(176,60)` is `...064799`, exact `...064800`; through the app `nCr(176,60)-700938637298704280812242467451564851471559064800` is `-1`. Today's loop gives `-9.8e-23` there (also not 0, but not a whole unit).
- Cause: `beta` in BigReal is accurate to about $10^{-48}$ relative, so from about $10^{47}$ up the error passes 0.5 and `round` takes the neighbor.
- nPr: no error up to 50 digits (`a <= 400`, `b <= 40`).
- `beta` in `cpp_dec_float<100, std::int64_t>`, rounded, then converted to BigReal: 0 of 35262 wrong; `nCr(1000000,500000)` 0.09 ms against 1.4 ms in BigReal (`-O2`, scratch `ncr100.cpp`). With `cpp_dec_float_100` (32-bit exponent) `nCr(100000000000,50000000000)` wrongly becomes `inf`, so the exponent type must stay 64-bit as BigReal's.
- Applied (`choose` through `calc_detail::WideReal`): `ncr_dump.cpp` on the real `Calculator` gives 0 of 35262 nCr and 0 nPr wrong; `nCr(176,60)-700938637298704280812242467451564851471559064800` is `0` through the app.

## 2026-11-18, fix/factorial-exact: factorial of a whole number (#261)

`std::tgamma` misses a whole number by a few ulp: master gives `18!` `6.4023737057280010e+15` (exact 6402373705728000), `21!` `5.1090942171709432e+19` (exact 51090942171709440000, which a double holds), `100!` `9.332621544394414e+157` (correctly rounded `…415e+157`).

Boost has correctly rounded factorial tables: `boost::math::factorial<double>` up to `max_factorial<double>::value` = 170, `factorial<BigReal>` up to 100, exact to 50 digits. C++ probe, `g++ -O2 -DNDEBUG`, best of 5:

| n | double `tgamma` | double table | BigReal `tgamma` | BigReal table | BigReal product loop |
|---|---|---|---|---|---|
| 21 | 79 ns | 0.2 ns | 146 ns | 3 ns | 264 ns |
| 100 | 76 ns | 0.2 ns | 54410 ns | 3 ns | 1398 ns |
| 170 | 76 ns | 0.2 ns | 112572 ns | none | 2392 ns |

A throw and catch costs 720 ns.

Tried and dropped:

- An exact Rational kernel whose overflow retried in BigReal `tgamma`: exact, but `100!` went from 0.6 µs to 58.5 µs through `evaluate_branch` (Release, best of 5 runs of 200).
- The double table alone: fast, but `25!` does not fit a double, so `25!-15511210043330985984000000` stays `71303168`. An exact result past int64 is a BigReal, as for `3^40`.

Kept: an int64 kernel up to 20! from the double table; past it the row retries in BigReal, which reads the BigReal table up to 100! and `tgamma` past it; a fraction retries in double. A whole double, such as `2e1`, reads the double table up to 170!. Through `apply` from Python, Release, best of 5 runs of 200, master against the branch, in µs:

| Input | Master | Branch |
|---|---|---|
| 5!, 18! | 1.2 | 1.2 |
| 21!, 25!, 100!, Γ(23) | 1.3 | 4.5 to 4.8 |
| 101! | 1.3 | 64.2 |
| 170! | 1.3 | 119.1 |
| 171! | 113.4 | 117.7 |
| (1/2)! | 1.2 | 3.4 |

The 3 µs from 21! up is the throw and the retry. From 101! to 170! the BigReal `tgamma` costs what master already paid from 171! up.

## 2026-11-26, fix/gcd-lcm-past-int64: an integer that sits just under itself in BigReal's guard digits (#288)

`cpp_dec_float` divides through a Newton-Raphson reciprocal (the note on `trunc_div` in `calc/internal/helpers.hpp`), so an exact division of BigReals can land just under its integer quotient. `3^{40}` and `3^{39}` are past int64, so `3^{40}/3^{39}` runs in BigReal and is `2.999999999999999999999999999999999999999999999999999999999999999999998944`: 3 at the 50 digits BigReal advertises, below it in the guard digits (relative error 3.5e-70). `3^{40}*3^{-39}`, `(1/3)^{40}*3^{41}`, `\frac{3^{40}}{3^{39}}` and `6^{30}/2^{30}/3^{29}` reach the same value. `10^{60}/10^{59}` and `2^{70}/2^{69}` divide exactly.

Every op that reads an integer from it, origin/master 4f1ad15 and this branch alike (`scripts/native_probe eval`):

| Input | Expected | TCalc |
|---|---|---|
| (3^{40}/3^{39})! | 6 | 2 |
| gamma(3^{40}/3^{39}) | 2 | 1 |
| (7^{30}/7^{29})! | 5040 | 720 |
| gamma(7^{30}/7^{29}) | 720 | 120 |
| (11^{20}/11^{19})! | 39916800 | 3628800 |
| (13^{20}/13^{19})! | 6227020800 | 479001600 |
| (2\*3^{40}/3^{39})! | 720 | 120 |
| (3^{40}/3^{39})^{2}! | 362880 | 40320 |
| mod(3^{40}/3^{39},3) | 0 | 2.99999999999999999999999999999999999999999999999999 |
| mod(7^{30}/7^{29},7) | 0 | 6.99999999999999999999999999999999999999999999999999 |
| intdiv(3^{40}/3^{39},1) | 3 | 2 |
| intdiv(11^{20}/11^{19},1) | 11 | 10 |
| nCr(3^{40}/3^{39},2) | 3 | choose is only defined for integers |
| nPr(3^{40}/3^{39},2) | 6 | permute is only defined for integers |
| gcd(3^{40}/3^{39},6) | 3 | gcd is only defined for integers |
| floor(3^{40}/3^{39}) | 3 | 3 |
| (-8)⌄(3^{40}/3^{39}) | -2 | -2 |
| (3^{40}/3^{39}+1/2)! | 11.631728396567448929144224109426265262108918305803 (50 digits, python-flint) | 11.631728396567448929144224109426265262108918305803154897697823558167276 |

Where each goes wrong:

- `Calculator::fact` and `Calculator::gamma` on BigReal (`combinatorics.cpp`) test `snapped_whole(a)`, which sees 3, then index Boost's table with `a.convert_to<unsigned>()`, which truncates the unsnapped value to 2. `scripts/native_probe kernel fact big:2.999999999999999999999999999999999999999999999999999999999999999999998944` is `2`: the kernel is the first wrong layer. The table index came with 93e1159 (#261, 2026-11-18). Before it both ran Boost `tgamma`, which gives `5.999999999999999999999999999999999999999999999999999543` and `2.000000000000000000000000000000000000000000000000000380`, right at 50 digits (C++ probe against Boost, -O2). So the factorial and gamma rows are a regression of #261's fix (PR #265): cb86888, its parent, built and run through `evaluate_branch` and `format_result`, gives `6`, `2`, `5040`, `720`, `39916800`; `mod`, `intdiv`, `nCr`, `nPr` and gcd are the same there as on master.
- `mod` and `intdiv` run `trunc_div` (f6b340a), which catches a quotient that lands under its integer when the operands are exact, not an operand that is already under it: `trunc(2.999.../3)` is 0 and the remainder `2.999...` is under 3.
- `nCr`, `nPr` and gcd refuse it: they read the integer exactly, guard digits included.
- `floor`, `trunc`, `ceil` and the root degree snap first (`snap_integer`, c92ceb4, 2026-08-21) and are right.

Not the multiprecision mode's (#275): the value is right to 50 digits, inside the default's line, and `6` against `2` is a wrong integer, not a lost digit. The residue shows on its own: `3^{40}/3^{39}-3` is `-1.056e-69`. No issue mentions guard digits, `snap_integer`, `trunc_div` or this operand (searched 2026-11-26).

## 2026-11-28, fix/integer-under-guard-digits (origin/master 0e4dc40): Boost's BigReal division (#288)

Read in Boost 1.83's `cpp_dec_float.hpp` and measured in scratch C++ programs (`g++ -O2 -DNDEBUG`), each result compared with the exact `cpp_rational`:

- `operator/=` is `a * (1/b)`: `calculate_inv` (Newton-Raphson from a double estimate, at 12, 24 and 48 digits, each step at `(digits+10)*2` digits), then `operator*=`. Its only shortcut is two identical operands, which give `1`.
- `operator*=` forms the whole product and keeps its top limbs: it truncates, it does not round. `cpp_dec_float_50` holds 10 limbs of 8 digits (`max_digits10` 80) and promises 50 (`digits10`).
- 20000 random `a/b`, `a` and `b` of up to 40 digits: 355 exact, 19371 under, 274 over; worst relative error `1.0e-64`, spread evenly from `1e-65` to `1e-72`. `1/b` alone: 19364 under, 289 over, 347 exact.
- 20000 exact integer quotients `(b*k)/b`: 520 right, 19480 off, worst `1.1e-64`.
- 20000 products whose result fits the held digits: all exact.
- Cost per operation, 4000 pairs, best of 5: add 52 ns, mul 108 ns, div 533 ns, `1/b` 542 ns.

So the division is good to about 64 digits, mostly low, and the 50 promised are always right: Boost keeps its contract. A quotient read past the 50 digits (an integer read with `convert_to`, a `trunc`, an exact `whole`) reads the noise.

A candidate check repairs it with Boost's own operations: `q = a/b`, `c` is `q` rounded to 62 digits (a multiplication by a power of ten, `round`, the power back), and `c` is taken when `c*b == a`. Over 12318 integer and half quotients and 23992 short-decimal ones, all exact at 62 and 63 digits, 20 off at 64, 2474 off at 66; `(2*10^{60}+1)/2` keeps its `.5`, `1/7` and `10/3` are unchanged; 0.5 µs to 1.1 µs per division. Tried and dropped: snapping to 50 digits (it takes `10^{60}+1/2` for an integer), dividing in `WideReal` (100 digits is the multiprecision mode's), and a gcd reduction to Boost's long division by a `unsigned long long` (13 µs, a divisor under `10^8` only, and `1/7` wrong from the 63rd digit).

Applied as `calc_detail::checked_div` (`calc/internal/helpers.hpp`), Release build, best of 5: `Calculator::div` on (`3^{40}`, `3^{39}`) 518 ns before, 1118 ns after; on (`1`, `7`) 505 ns before, 1109 ns after (20000 calls, scratch program linked against `libcalc_core.a`). `\sum_{n=1}^{2000} 3^{40}/(3^{39}+n)` through `evaluate_branch`: 14.15 ms before, 15.67 ms after.

The same value with no division stays wrong on 08dcdf7: `3^{-39}` next to a BigReal is the BigReal `1/3^{39}`, already cut at the held digits, so the product is under 3. Result line: `(3^{40}*3^{-39})!` gives `2` (FLINT `6`), `ln((3^{40}*3^{-39})/3)` gives `-3.53e-70` (FLINT `0`), `ln(((1/3)^{40}*3^{41})/3)` gives `-1.4826626e-65` (FLINT `0`). Fixed later in this branch: a fraction beside a BigReal divides once (eddf38c), a BigReal product snaps at 62 digits (78a12c0). Cost of the product snap, Release: `Calculator::mul` on BigReals 87 ns to 325 ns; `\sum_{n=1}^{2000} 3^{40}*sqrt(n)` 15.62 ms to 16.44 ms; `\prod_{n=1}^{300} (1+1/(3^{40}+n))` 2.14 ms to 2.19 ms. On 2026-11-30 `checked_div` took `scalbn` in place of powers of ten read from text (6f3de90): `apply` on a BigReal division, Release, median of 20000, 1105 to 1172 ns before, 925 to 950 ns after.

## 2026-11-28, fix/integer-under-guard-digits (78a12c0): a BigReal base under an exact exponent p/q

Found by the branch review once the snap read 62 digits: `(2^{90})^{1/3}` held `1073741823.99...9347` (relative `6e-57`), so `floor` gave `1073741823`; `(3^{60})^{1/60}` held `2.99...9459` (`1.8e-51`), `floor` `2`. The 50-digit snap had hidden it. `apply` lifted `1/q` to BigReal and Boost's `pow` (`exp(y*ln x)`) missed the exact root in its 50th digit; the `RootExponent` rewrite to a root ran only for a negative base. `\root{2^{90}}{3}` gave `1073741824` exactly: `newton_root` rounds to 50 digits and keeps that when its power is the radicand.

Fixed in `apply`: a BigReal base takes `root(x, q)^p`, the root first, as the negative base now does too. Release, `native_probe apply pow --time 2000`, median: `x^(1/60)` 30.7 to 33.4 µs, `x^(59/60)` 30.9 to 34.9 µs, `x^(1/3)` 5.9 to 7.2 µs before, 8.7 to 9.6 µs after, `x^(2/7)` 7.6 to 10.8 µs, a negative base 11.3 µs unchanged.

An inexact root is unchanged, against FLINT, on 78a12c0 and with the fix alike: `(10^{40}+3)^(1/2)` `2.06e-49`, `(3^{60}+5)^(59/60)` `1.06e-49`, `(3^{60}+5)^(-7/3)` `3.60e-50`, `(2^{90}+1)^(2/7)` `3.17e-54`. `newton_root` starts at Boost's `pow` and stops at `numeric_limits<BigReal>::digits` (50 digits), so it hands back the guess. Every digit of an inexact BigReal root is the multiprecision mode's (#275: "every digit of the 50-digit BigReal" with the mode on); the default keeps only an exact root exact, which this fix does. Do not reopen it in a default-mode bug.

`mod(8^{4000/3},3)` gives `9.6e+1134`: `2^{4000}` is past BigReal's 80 digits; the same on 78a12c0.

## 2026-11-30, fix/rational-mod (on master 2986617): mod of exact operands (#262)

Time, Debug build, `scripts/native_probe eval EXPR --time 40`, the faster of two runs; master 2986617 / the Rational `mod` through int256 only / with the int64 path for two integers (221b7dc):

| Input | master | int256 only | int64 path |
| --- | --- | --- | --- |
| mod(7,3) | 6.6 µs | 10.2 µs | 6.4 µs |
| mod(-7,3) | 13.4 µs | 16.1 µs | 12.0 µs |
| intdiv(7,3) | 8.6 µs | 10.0 µs | 6.2 µs |
| mod(7/2,1/3) | 23.4 µs | 26.0 µs | 24.5 µs |
| intdiv(7/2,1/3) | 24.8 µs | 26.1 µs | 24.4 µs |
| \sum_{n=1}^{10000} intdiv(n,7) | 107.7 ms | 118.5 ms | 84.9 ms |
| \sum_{n=1}^{10000} mod(n,7) | 65.2 ms | 117.4 ms | 84.0 ms |

The `mod(n,7)` sum stays slower than master because its accumulator is a Rational now, not a double: the `intdiv(n,7)` sum, Rational on both, costs the same 84 ms. Release not measured.

A remainder past int64 retries in BigReal; against python-flint (`scripts/probe eval EXPR --ref`): `mod(1/3,1/9223372036854775807)` relative error `4.76e-51`, `mod(1/4000000007,1/4000000009)` `2.87e-63`.
