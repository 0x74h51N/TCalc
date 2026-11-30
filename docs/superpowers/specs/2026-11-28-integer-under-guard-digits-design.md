# A BigReal division that lands under its exact quotient

Issue #288, milestone 22 (First release). Measured on 2026-11-28 on `fix/integer-under-guard-digits`, which is origin/master 0e4dc40 with no change, through `tokenize`, `evaluate_branch` and `format_result`; the expected values from python-flint 0.9.0; the Boost measurements in C++ against Boost 1.83's `cpp_dec_float_50`, `g++ -O2 -DNDEBUG`, scratch programs. The guard-digit finding of 2026-11-26 is in `docs/superpowers/findings/combinatorics.md`.

## The bug

BigReal is a decimal floating point: 50 digits promised, about 73 held. `cpp_dec_float` divides as `a * (1/b)` (`operator/=`: `calculate_inv`, then `operator*=`). `1/b` is cut at the held digits, so a quotient that is exact in decimal comes out under it: `3^{40}/3^{39}` is `2.99...99894400`, and `3^{40}/3^{39}`, `3^{40}*(1/3^{39})` and `1/3^{39}*3^{40}` are the same value to the last digit. Over 12318 divisions of integers held exactly whose quotient is an integer or a half, 10325 land off it; over 23992 divisions of short decimals with an integer quotient (`0.016/0.002`), 2998 do. The worst relative error seen is `1e-64`.

The promised 50 digits are right; the held digits are not, where a correctly rounded division would be exact, as an IEEE double division is. The noise leaks out two ways:

- An op that leans on the last digits shows it: `ln((3^{40}/3^{39})/3)` is `-3.53e-70`, `((3^{40}/3^{39})/3)^{10^{60}}` is `0.99999999964700000006`; both are exact `0` and `1`.
- An op that reads an integer reads it: `(3^{40}/3^{39})!` is `2`, `mod(3^{40}/3^{39},3)` is `3`, `gcd(3^{40}/3^{39},6)` is `only defined for integers`.

The value is not past BigReal: `3^{40}`, `3^{39}` and `3` are all held exactly, far under the `10^{72}` where an integer is the multiprecision mode's (#275).

## Approaches

- A. Snap every integer read to 50 digits (`snap_integer`). Rejected: it cannot tell the noise (`1e-64` relative) from a fraction BigReal holds exactly. `mod(10^{60}+1/2,1)` is `0.5` today and would be `0`; `gcd(10^{60}+1/2,3)` is `only defined for integers` today and would be `1`, against the exact `whole` #247 chose for gcd (7d6d4d0).
- B. Divide in `WideReal` (100 digits) and round back. Rejected: 100 digits is the multiprecision mode's.
- C. Reduce both integers by their gcd in `cpp_int` and use Boost's long division by a `unsigned long long`. Rejected: 13 µs per division against 0.5 µs, Boost's long division takes only a divisor under `10^8`, and it gave `1/7` wrong from the 63rd digit.
- D. Check the quotient with Boost's own product. Chosen; below.

## The division

A helper in `calc/internal/helpers.hpp`, beside `trunc_div`, divides two BigReals; `Calculator::div(const BigReal &, const BigReal &)` (`calc/arithmetic.cpp`) and `trunc_div` both call it:

1. `q = a / b`, as today. A `q` that is 0, infinite or nan is the result as it is.
2. `c` is `q` rounded to 62 significant digits: `scalbn` by a power of ten, `round`, and `scalbn` back. All three are exact in a decimal type.
3. When `c * b == a`, the result is `c`; otherwise `q`.

Boost's product is exact where it fits the held digits (`3^{40}-3*3^{39}` is `0`), so `c` is taken only when its product with `b` gives `a` back to the last held digit: `c` is then the quotient to the held digits, never farther from it than `q`. A quotient longer than 62 digits never passes, and `q` stays as it is today. The 62 digits only decide how many quotients are repaired, never what is accepted: at 62 and 63 digits all 36310 measured divisions are exact, at 64 digits 20 stay off, at 66 digits 2474.

Cost: 0.5 µs to 1.1 µs per BigReal division, exact quotient or not (12318 exact and 20000 inexact divisions, five runs, 1.05 to 1.12 µs). The double and Rational divisions do not change.

## Reading the integer

With the division exact, the quotient is a BigReal integer, and two readers refuse every BigReal:

- `require_integer` (`eval/eval.cpp`), the bounds of `\sum` and `\prod`: a BigReal bound that is `whole` and within int64 is that integer.
- nCr and nPr: the op row has the Int64 arm only (`int_binary`). `coerce` (`eval/eval.cpp`) first turns a BigReal into a double, then refuses every operand that is not an Int64. A BigReal operand of an Int64-only op that is `whole` and within int64 becomes an Int64 before that demotion. (My call: #288 lists nCr and nPr. A whole Rational or double, `nCr(10/2,2)` and `nCr(5.0,2)`, is a separate question and not in this spec.)

Every integer reader goes through `snap_integer` at 62 digits (`kBigRealRightDigits`, shared with the division): `trunc`, `floor`, `ceil`, `fact`, `gamma`, `trunc_div` (`mod`, `intdiv`), gcd's `whole_operand` and `whole_int64`. At 62 digits `10^{60}+1/2` keeps its `.5`, which a 50-digit snap took for an integer.

## Cases

Expected is python-flint, at 20 digits where it is not exact; Now is the result line on 0e4dc40 and After on 6f3de90, 20 significant digits.

### An exact quotient, one division

The result line shows the quotient right; Held is the value to 75 significant digits (`decimal_text(value, 75)`), where the noise is.

Input | Expected | Now | Held | After
--- | --- | --- | --- | ---
3^{40}/3^{39} | 3 | 3 | 2.999999999999999999999999999999999999999999999999999999999999999999998944 | 3
\frac{3^{40}}{3^{39}} | 3 | 3 | 2.999999999999999999999999999999999999999999999999999999999999999999998944 | 3
7^{30}/7^{29} | 7 | 7 | 6.99999999999999999999999999999999999999999999999999999999999999999999999 | 7
11^{20}/11^{19} | 11 | 11 | 10.999999999999999999999999999999999999999999999999999999999999999999968927 | 11
(2\*3^{40})/3^{39} | 6 | 6 | 5.999999999999999999999999999999999999999999999999999999999999999999997888 | 6
3^{80}/3^{40} | 12157665459056928801 | 12157665459056928801 | 12157665459056928800.9999999999999999999999999999999999999999999999999957223 | 12157665459056928801
3^{40}/3 | 4052555153018976267 | 4052555153018976267 | 4052555153018976266.99999999999999999999999999999999999999999999999999999594 | 4052555153018976267
3^{40}/3^{38} | 9 | 9 | 8.999999999999999999999999999999999999999999999999999999999999999999999264 | 9
7^{30}/(2\*7^{29}) | 7/2 | 3.5 | 3.499999999999999999999999999999999999999999999999999999999999999999999984 | 3.5
3^{41}/(2\*3^{39}) | 9/2 | 4.5 | 4.499999999999999999999999999999999999999999999999999999999999999999996593 | 4.5
2^{70}/2^{69} | 2 | 2 | 2 | 2
10^{60}/10^{59} | 10 | 10 | 10 | 10

### An exact quotient, shown by ln or a power

The quotient over its own value is `1`; its `ln` is `0` and its power is `1`, so the noise shows on the result line with no addition or subtraction.

Input | Expected | Now | After
--- | --- | --- | ---
ln((3^{40}/3^{39})/3) | 0 | -3.53e-70 | 0
ln((\frac{3^{40}}{3^{39}})/3) | 0 | -3.53e-70 | 0
ln((7^{30}/7^{29})/7) | 0 | -3e-72 | 0
ln((11^{20}/11^{19})/11) | 0 | -2.826e-69 | 0
ln((7^{30}/(2\*7^{29}))/3.5) | 0 | -6e-72 | 0
ln((2^{70}/2^{69})/2) | 0 | 0 | 0
((3^{40}/3^{39})/3)^{10^{60}} | 1 | 0.99999999964700000006 | 1
((11^{20}/11^{19})/11)^{10^{60}} | 1 | 0.99999999717400000399 | 1
((10^{60}/10^{59})/10)^{10^{60}} | 1 | 1 | 1

### Near an integer and not one, one division

One operand is moved by 12 (or 3), which a double loses (`3^{39}\pm 12` is `3^{39}` in double), or holds a fraction past the 50 promised digits. None may become an integer. All are right today except `((3+10^{-60})\*7)/7`, whose exact quotient `3+10^{-60}` is held with noise; the checked division makes it exact.

Input | Expected | Now | Held | After
--- | --- | --- | --- | ---
3^{40}/(3^{39}-12) | 3.0000000000000000089 | 3.0000000000000000089 | 3.000000000000000008883284407167555834088870358864574816906444781408703936 | 3.0000000000000000089
3^{40}/(3^{39}+12) | 2.9999999999999999911 | 2.9999999999999999911 | 2.999999999999999991116715592832444218519624213552914141906180325334153854 | 2.9999999999999999911
(3^{40}+12)/3^{39} | 3.0000000000000000030 | 3.000000000000000003 | 3.000000000000000002961094802389185269261541024218610086536920769361575671 | 3.000000000000000003
(3^{40}-12)/3^{39} | 2.9999999999999999970 | 2.999999999999999997 | 2.999999999999999997038905197610814730738458975781389913463079230638422217 | 2.999999999999999997
(2\*3^{40}+12)/3^{39} | 6.0000000000000000030 | 6.000000000000000003 | 6.000000000000000002961094802389185269261541024218610086536920769361574616 | 6.000000000000000003
3^{40}/(3^{39}-3) | 3.0000000000000000022 | 3.0000000000000000022 | 3.000000000000000002220821101791888953590171223552004096082606516606154267 | 3.0000000000000000022
11^{20}/(11^{19}+12) | 10.999999999999999998 | 10.999999999999999998 | 10.999999999999999997841694521089433673865336025216609304256370909571549629 | 10.999999999999999998
7^{30}/(7^{29}-12) | 7.0000000000000000000 | 7 | 7.000000000000000000000026087720067069476982889145832938777777896101436621 | 7
(2\*10^{60}+1)/2 | 1.0000000000000000000e+60 | 1e+60 | 1000000000000000000000000000000000000000000000000000000000000.5 | 1e+60
((3+10^{-60})\*7)/7 | 3.0000000000000000000 | 3 | 3.000000000000000000000000000000000000000000000000000000000000999999999996 | 3

### Near an integer and not one, shown by ln, a power or mod

Input | Expected | Now | After
--- | --- | --- | ---
ln((3^{40}/(3^{39}+12))/3) | -2.9610948023891852649e-18 | -2.9610948023891852649e-18 | -2.9610948023891852649e-18
ln((7^{30}/(7^{29}-12))/7) | 3.7268171524384967118e-24 | 3.7268171524384967118e-24 | 3.7268171524384967118e-24
((3^{40}/(3^{39}+12))/3)^{10^{18}} | 0.051762216741947073031 | 0.051762216741947073031 | 0.051762216741947073031
mod((2\*10^{60}+1)/2,1) | 1/2 | 0.5 | 0.5
mod(((3+10^{-60})\*7)/7,1) | 1.0000000000000000000e-60 | 9.99999999996e-61 | 1e-60

### The ops that read an integer

Input | Expected | Now | After
--- | --- | --- | ---
(3^{40}/3^{39})! | 6 | 2 | 6
gamma(3^{40}/3^{39}) | 2 | 1 | 2
(7^{30}/7^{29})! | 5040 | 720 | 5040
(11^{20}/11^{19})! | 39916800 | 3628800 | 39916800
(13^{20}/13^{19})! | 6227020800 | 479001600 | 6227020800
((2\*3^{40})/3^{39})! | 720 | 120 | 720
(3^{40}/(3^{39}-12))! | 6.0000000000000000670 | 6.000000000000000067 | 6.000000000000000067
((3^{40}+12)/3^{39})! | 6.0000000000000000223 | 6.0000000000000000223 | 6.0000000000000000223
gamma(3^{40}/(3^{39}+12)) | 1.9999999999999999836 | 1.9999999999999999836 | 1.9999999999999999836
mod(3^{40}/3^{39},3) | 0 | 3 | 0
mod(7^{30}/7^{29},7) | 0 | 7 | 0
mod(3,3^{40}/3^{39}) | 0 | 1e-64 | 0
mod((-3^{40})/3^{39},3) | 0 | -3 | 0
mod((3^{40}+12)/3^{39},3) | 2.9610948023891852693e-18 | 2.9610948023891852693e-18 | 2.9610948023891852693e-18
mod(3^{40}/(3^{39}+12),3) | 2.9999999999999999911 | 2.9999999999999999911 | 2.9999999999999999911
intdiv(3^{40}/3^{39},1) | 3 | 2 | 3
intdiv(11^{20}/11^{19},1) | 11 | 10 | 11
intdiv(3^{40}/(3^{39}+12),1) | 2 | 2 | 2
intdiv((3^{40}+12)/3^{39},1) | 3 | 3 | 3
intdiv(6,3^{40}/3^{39}) | 2 | 2 | 2
nCr(3^{40}/3^{39},2) | 3 | choose is only defined for integers | 3
nPr(3^{40}/3^{39},2) | 6 | permute is only defined for integers | 6
nCr(3^{40}/(3^{39}-12),2) | error | choose is only defined for integers | choose is only defined for integers
gcd(3^{40}/3^{39},6) | 3 | gcd is only defined for integers | 3
lcm(3^{40}/3^{39},4) | 12 | lcm is only defined for integers | 12
gcd(7^{30}/7^{29},21) | 7 | gcd is only defined for integers | 7
gcd((3^{40}+12)/3^{39},6) | error | gcd is only defined for integers | gcd is only defined for integers
gcd(3^{40}/(3^{39}+12),6) | error | gcd is only defined for integers | gcd is only defined for integers
gcd(10^{60}+1/2,3) | error | gcd is only defined for integers | gcd is only defined for integers
\sum_{n=1}^{3^{40}/3^{39}} n | 6 | Sum limits must be whole numbers. | 6
\prod_{n=1}^{3^{40}/3^{39}} n | 6 | Product limits must be whole numbers. | 6
\sum_{n=3^{40}/3^{39}}^{5} n | 12 | Sum limits must be whole numbers. | 12
\sum_{n=1}^{3^{40}/(3^{39}+12)} n | error | Sum limits must be whole numbers. | Sum limits must be whole numbers.

### The same value with no division

`3^{-39}` is the Rational `1/3^{39}`; next to a BigReal it became the BigReal `1/3^{39}`, cut at the held digits before the product. Held is on 0e4dc40. A fraction beside a BigReal now divides once (`Trait::ExactFraction`: `x*(p/q)` is `(x*p)/q` through the checked division), and a BigReal product snaps at 62 digits.

Input | Expected | Now | Held | After
--- | --- | --- | --- | ---
3^{40}\*3^{-39} | 3 | 3 | 2.999999999999999999999999999999999999999999999999999999999999999999998944 | 3
(3^{40}\*3^{-39})! | 6 | 2 | 2 | 6
ln((3^{40}\*3^{-39})/3) | 0 | -3.53e-70 | -3.53000000000000000000000000000000000000000000000000000000000000000000062304e-70 | 0
(1/3)^{40}\*3^{41} | 3 | 3 | 2.999999999999999999999999999999999999999999999999999999999999999955520125 | 3
ln(((1/3)^{40}\*3^{41})/3) | 0 | -1.4826626e-65 | -1.48266260000000000000000000000000000000000000000000000000000000001099144193e-65 | 0

### Found during the work

The 62-digit snap showed a power that misses its exact root: Boost's `pow` on the lifted exponent `1/q` is right to about 50 digits. A BigReal base under an exact exponent `p/q` now takes `root(x, q)^p`, the root first, as a negative base does. The noise from `sqrt` reaches the readers' own snaps. After is on 6f3de90.

Input | Expected | After
--- | --- | ---
floor((2^{90})^{1/3}) | 1073741824 | 1073741824
((3^{60})^{1/60})! | 6 | 6
mod(\root{3^{60}}{3/2},3) | 0 | 0
gcd(\sqrt{3^{42}},3) | 3 | 3
(\sqrt{3^{42}}/3^{20})! | 6 | 6
3^{40}\*(5/(2\*3^{39})) | 15/2 | 7.5
ln((3^{40}\*(5/(2\*3^{39})))/7.5) | 0 | 0
trunc(10^{60}+1/2) | 10^{60} | 1e+60
(-9223372036854775807-1)^{-1/3} | -1/2097152 | -4.76837158203125e-07

## Not in this spec

- A whole Rational or double in nCr, nPr (`nCr(10/2,2)`, `nCr(5.0,2)`).
- An operand past `10^{72}` (`3^{200}/3^{199}`): it is rounded before the division (#275).
- `mod` and `intdiv` past `10^{72}`: a wrong number where `needs multiprecision mode` is the answer (#291).
- Every digit of an inexact BigReal root: the multiprecision mode's (#275).
- The test `gcd-bigreal-just-under-integer` (`tests/py/e2e/test_reductions_e2e.py`) pins today's `only defined for integers` for `gcd(3^{40}/3^{39},6)`; this spec turns it into `3`.

## Tests

- The division rows go in red first, then the fix: the rows of a 0 result in `test_bigreal_exact_results` or the golden table of `tests/py/e2e/test_eval_e2e.py`, whichever holds today's BigReal rows of their kind; the error rows where their kind is tested today.
- The rows of the ops after the division, red first, then the two readers.
- The helper's rows (an exact integer quotient, an exact half, a quotient past 62 digits, 0, a division by an infinity) in the BigReal table of `src/native/tests/unit/test_arithmetic.cpp`, red first.
- The cost of `Calculator::div(BigReal, BigReal)` before and after, in a Release build.
