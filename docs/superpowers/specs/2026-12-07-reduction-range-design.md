# Reductions past int64 and past double's range

Issues #253 and #242, with the cases their comments add; milestone 22 (First release). Measured on 2026-12-07 on master 79d182a with `scripts/probe eval` and `layers`, `scripts/native_probe eval` (with and without `--no-closed-forms`) and `promote`.

This spec fixes the wrong answers. A result that is the double nearest the exact value (an Int64 mean or median past $2^{53}$, an Int64 beside a double in a list) is #322, a mode path of #275.

## The bugs

A reduction (`sum`, `mean`, `median`, `var`, `varp`, `std`, `stdp`, `min`, `max`, `gcd`, `lcm`) runs one kernel of `calc/statistic.cpp` or `calc/number_theory.cpp` on the collection's arm. `scripts/native_probe eval` gives the same wrong values as the app, so the binding is not involved.

An Int64 column, #253:

- `sum_scalar` adds in `__int128` and casts the total back to int64 with no range check (`statistic.cpp:225`), so it wraps to the wrong sign.
- `variance_scalar` reads every item as a double (`:260`), so two items past $2^{53}$ lose their distance: `var(9007199254740993,9007199254740995)` is 8, not 2. `stddev` is its square root.

A Double or Complex column, #242:

- `neumaier_sum` and `neumaier_sum_map` (`:38`, `:71`): once the running sum overflows, the compensation term is `inf - inf`, and the result `sum + c` is nan.
- `mean_pair` averages the middle pair as `(a+b)/2` (`:90`), which overflows to inf.
- `variance_scalar` squares the deviations in double (`:264`): `d*d` overflows (nan through the compensated sum) or underflows to 0.
- A total divided in double underflows to 0 (`mean(5e-324,0)`), and a total in the subnormal band loses digits (`sum(1e-320,1e-320)`).

Why `apply` does not catch the double ones: `promote_range` runs after every op, reductions included, but `widen_escaped` requires the op's row to have the wide arm (`eval.cpp:202`), and a reduction row has only `Coll` (`reduce()`, `ops.hpp:1034`). `outside_double_range` reads inf and the subnormal band, not nan. `promote_range` reads a double or a Complex result, not a Point. The wide arms themselves are right: `sum((1e400,1),(1e400,1))` is `(2e+400, 2)`, `std(1e400,-1e400)` is `1.4142135623730950488e+400`, `mean(1e400i,1e400i)` is `1e+400i`.

A closed-form iterated op whose exact total passes int64, #253's comment: `value_from_big_rational` (`eval/closed_forms.cpp:140`) converts it to double. It is reached for this by the Faulhaber sum (`:1232`) and the constant-body product (`:1305`). Its comment says "matching brute", but the brute force loop now gives the exact BigReal (`native_probe eval --no-closed-forms`). The result is an exact integer, which #275 keeps exact in both of its modes. The geometric sum and `\prod_{n=1}^{30} n` already give a BigReal.

## Decisions (human agent, 2026-12-07)

- A double or complex result a double cannot give is answered by its reducer, in the wide arm: the kernel that computed it reads it at the end of the pass it makes anyway and runs again on its column lifted to BigReal or BigComplex (after the review of 2026-12-07; `apply` ran it first, see Approaches). A result a double cannot give is an inf, the nan a compensated sum makes of one, a subnormal, or a 0 whose total is not 0.
- A zero is the reducer's own answer: the kernel sees the column, so an ordinary 0 (a zero-mean list, a constant list's variance, a list holding 0) costs nothing, where `apply`'s zero test ran a whole column again in BigReal (measured below, x22 to x85).
- A Point result needs nothing of its own: `reduce_points` runs the kernel on each column, so each part is read as a scalar result is.
- Only the kernels whose arithmetic can leave the range read it: `sum`, `mean`, `median`'s mean of a pair, `var` and so `std`. `min`, `max` and `median` of an odd count select an item, and the item is the answer (`min(5e-324,1)` is the float `5e-324`, as on master and as `5e-324` typed alone).
- An Int64 sum past int64 is the BigReal of its exact `__int128` total, read once; the loop does not run again. An Int64 variance is exact up to its squares and stays a double (after the review of 2026-12-08; it ran a BigReal arm before, see the Int64 column).
- An Int64 mean or median past $2^{53}$ stays the double it is today: it is the nearest double, #322.
- A closed form past int64 is a BigReal, as brute force gives.
- A collection lifts a double to BigReal or BigComplex by its shortest decimal, as a scalar op does. Its own conversion reads the double's binary value, and a BigReal variance beside a double part would show it.
- The branch is compared with master for precision and for performance before it is merged.

## Approaches

For the double side:

- A. Widen in `apply`'s `promote_range`, the rule every scalar op follows. Implemented first and rejected after the review of 2026-12-07: `apply` sees the collection, not the column, so it needed a lift of whole collections (`lift_items`, the Collection arms of `lift_to_big` and `lift_to_big_complex`), the `Coll` arm counted as wide in `widen_escaped`, a zero rule of its own (`ExactZero` on every reducer row), and a second rule for a Point result read part by part; and the kernels still had to read their own underflow, which only they see.
- B. Each reducer reads its own double result and runs its wide arm on the lifted column. Chosen: one test at the end of each kernel's pass, and a point's parts come through `reduce_points` for free.
- C. Run every reduction of doubles in BigReal. Rejected: every mean of doubles would pay for BigReal arithmetic.

For the Int64 side the check is in the kernel: a wrapped total is a valid int64, so nothing after the kernel can see it.

- The sum reads the exact `__int128` total once in BigReal. Lifting the column and running the BigReal arm was rejected: it adds every item again when the total is already exact.
- The variance keeps the total and each deviation exact: `S` in `__int128`, and each `n*x - S` there too ($n \cdot 2^{63} < 2^{127}$); only the squares go to double. Running the BigReal arm for an item past $2^{53}$ was built first and rejected: it cost x13.9 at 1,000,000 items, missed a mean of a half below $2^{53}$ (`var(9007199254740992,9007199254740991)` is `1.0` on master, `0.5` exact), and gave a constant column past $2^{53}$ a BigReal `0`.

## The design

### An Int64 column (`calc/statistic.cpp`)

- `sum_scalar`: a total outside int64 is the BigReal of the total, built straight from the `__int128` (Boost.Multiprecision converts it exactly; checked 2026-12-07 on `(2^63 - 1) * 123457`, `1138689841553980056804799` both ways). Inside int64 the total stays the Int64.
- `variance_scalar<std::int64_t>`: the total `S` in `__int128` in a first pass, then the compensated sum of `double(n*x - S)^2` in a second, divided by $n^2 (n - 1)$ (or $n^3$ for the population). A constant column gives exactly 0, and no integer column underflows or overflows a double. `stddev_scalar` takes the square root of the arm `variance_scalar` returned (a double variance that widened is a BigReal).

Under the bounds the sum is unchanged, and the variance makes the two passes it made before.

### A Double or Complex column (`calc/statistic.cpp`)

- `escaped(result, total)`: a result part that is not a normal double (`std::isnormal`) while its total part is not 0. That is an inf, the nan the compensated sum makes when its running sum reaches inf, a subnormal, or a 0 out of a total that is not 0. A complex result is read part by part (`mean(2,5e-324i)` underflows only its imaginary part). For `sum` the result is its own total.
- `lifted(items, target)` lifts the column item by item with `promote_item`, so the wide arm reads every item as a scalar op would, not a double total already rounded (`mean` of nine `5e-324` and eleven `0` is `2.25e-324`, not the `2.2e-324` of the rounded total lifted).
- `rerun_wide<T>(items, reduce)` runs the kernel's wide arm on the lifted column. A zero there is an overflow whose terms cancel and stays a T: `sum(1e308,1e308,-1e308,-1e308)` is `0.0`.
- `sum_scalar` and `mean_scalar` (double, Complex) test their result with `escaped` and call `rerun_wide` with a compensated wide sum (`neumaier_sum` over BigReal or BigComplex parts): a plain sum in 50 digits loses a term the double sum kept, so `sum(1,1e-308,-1)` would give 0 and `sum(1e200,1e308,1e308,-1e308,-1e308)` 0 instead of `1e+200`. A list that is BigReal already keeps its plain sum: compensating it cost x4 (100,000 items, 1.5 ms to 6.5 ms). `mean_pair` (double, for `median`) calls its own BigReal arm on the two items lifted with `to_big`: two items overflow only with one sign, so its wide result is never 0.
- `variance_scalar` (double): a column whose items are all equal (read in the pass that squares the deviations, each item against the first) has a variance of 0 whatever its mean rounds to, a double, so `var(1e308,1e308)` and `var(1.9e-200,1.9e-200,1.9e-200)` are `0.0`. Any other variance that is not a normal double runs the BigReal variance on the lifted column. The subnormal one is read here, because `std`'s square root would carry it back into the normal range (`std(2e-162,-2e-162)` was `3.1434555694052576e-162`, 11 % off).
- A zero out of a sum of doubles is no underflow: an addition of doubles cannot underflow (every double is a multiple of the smallest subnormal). A compensated sum can still cancel to 0 across many scales (`sum(1e40,1e20,1,-1e40,-1e20)` is `0.0`, on master too, where `1e40+1e20+1-1e40-1e20` written out is `-1e+20`): that is double arithmetic's precision, as for `+`, not the range.

### A collection's lift of a double (`collection/collection.cpp`)

`promote_item` lifts a double with `double_to_bigreal` and `double_to_bigcomplex`, and a Complex with `complex_to_bigcomplex`. They build the value from the double's binary value (`BigReal(d)`, `BF(d)`), where `to_big` and `to_big_complex` (`value.hpp`) read its shortest decimal (`detail::shortest_decimal`): `[0.1,1e400]` shows `0.10000000000000000555` today, where the double `1e308` widened by `1e308*10` is `1e+309`. `promote_item` calls `to_big` and `to_big_complex` in their place, and the three helpers are deleted rather than left as one-line forwarders. The Int64 and BigReal lifts stay: they are exact already.

This fix needs it: the wide rerun lifts its column with `promote_item`, and a point whose one column widens joins its other parts into the wide arm the same way (`mean((5e-324,1),(0,1))` is `(2.5e-324, 1)`).

### A closed form (`eval/closed_forms.cpp`)

`value_from_big_rational` gives `cpp_rat_to_big` (`:839`) for a value outside int64, in place of the double, and its comment says so. Its callers:

- The Faulhaber sum (`:1232`) and the constant-body product (`:1305`) return it: the cases below.
- A coefficient past int64 is an operand of `apply` in the periodic trig sum (`:1123`) and the geometric product (`:1275`, `:1278`): today a double, so `\sum_{n=1}^{5} 10^{20}*sin(nπ/2)` and `\prod_{n=1}^{3} 10^{20}*2^{n}` are floats where the same sum or product written out term by term is a BigReal. After, the operand is a BigReal and `apply` gives what the written-out form gives.
- The trig sum of a body that is not periodic (`trig_sum`, `\sum_{n=1}^{4} 10^{20}*sin(n)`) reads its coefficient as a double and runs in double: unchanged, a float 1 ulp from the term-by-term sum, a task of #275's multiprecision mode.
- The exact geometric sum (`:871`) and the periodic trig sum (`:1109`) reach it too, where their exact total passes int64: `\sum_{n=1}^{2} 10^{20}*2^{n}` is the BigReal `6e+20` (a double on master), as `+` gives it.
- `to_rational` readers (`:982`, `:1177`) get no Rational from a double or from a BigReal: unchanged.

## Cases

Expected is the exact value, written as the result line writes it; a BigReal shows 20 digits. "Now" is master 79d182a.

An Int64 column:

Input | Expected | Now
--- | --- | ---
sum(9223372036854775807,1) | BigReal 9223372036854775808 | -9,223,372,036,854,775,808
sum(9223372036854775807,9223372036854775807) | BigReal 18446744073709551614 | -2
sum(-9223372036854775807,-2) | BigReal -9223372036854775809 | 9,223,372,036,854,775,807
sum(-9223372036854775807,-9223372036854775807) | BigReal -18446744073709551614 | 2
sum((9223372036854775807,1),(1,1)) | (9223372036854775808, 2) | (-9223372036854775808, 2)
var(9007199254740993,9007199254740995) | float 2.0 | 8
varp(9007199254740993,9007199254740995) | float 1.0 | 4
std(9007199254740993,9007199254740995) | float 1.4142135623730951 | 2.82842712474619
var(9223372036854775807,9223372036854775805) | float 2.0 | 0
varp((9007199254740993,1),(9007199254740995,2),(9007199254740997,2)) | (2.6666666666666665, 0.2222222222222222) | (4, 0.2222222222222222)
var(9007199254740992,9007199254740991) | float 0.5 | 1.0
varp(9007199254740992,9007199254740991) | float 0.25 | 0.5
var(4503599627370496,4503599627370497) | float 0.5 | 1.0
var(9007199254740993,9007199254740993) | float 0.0 | 0.0 (a BigReal 0 on the branch before the review)

A closed form (the iterated op has no form without LaTeX):

Input | Expected | Now
--- | --- | ---
\sum_{n=1}^{2} 9223372036854775807 | BigReal 18446744073709551614 | 1.844674407370955e+19
\prod_{n=1}^{2} 9223372036854775807 | BigReal 85070591730234615847396907784232501249 | 8.507059173023462e+37
\prod_{n=1}^{2} 3037000500 | BigReal 9223372037000250000 | 9.223372037000249e+18
\sum_{n=1}^{4294967296} n | BigReal 9223372039002259456 | 9.223372039002259e+18
\sum_{n=1}^{3} n*4611686018427387904 | BigReal 27670116110564327424 | 2.767011611056433e+19
\prod_{n=1}^{3} 10^{20}*2^{n} | BigReal 6.4e+61, as (10^{20}*2)*(10^{20}*4)*(10^{20}*8) | float 6.4e+61
\sum_{n=1}^{5} 10^{20}*sin(nπ/2) (RAD) | BigReal 1e+20 | float 1e+20

A Double or Complex column:

Input | Expected | Now
--- | --- | ---
sum(1e308,1e308) | BigReal 2e+308 | nan
sum(-1e308,-1e308) | BigReal -2e+308 | nan
sum(1e308,1e308,-1e308) | BigReal 1e+308 | nan
sum(1.7976931348623157e308,1e292) | BigReal 1.7976931348623158e+308 | nan
sum(1e308,1e308,9223372036854775807) | BigReal 2e+308 | nan
sum(1e308i,1e308i) | BigComplex 2e+308i | nani
sum(1e308+1e308i,1e308) | BigComplex 2e+308+1e+308i | nan+1e+308i
sum((1e308,1),(1e308,1)) | (2e+308, 2) | (nan, 2)
mean(1e308,1e308) | BigReal 1e+308 | nan
mean(1e308,1e308,-1e308) | BigReal 3.3333333333333333333e+307 | nan
mean(1e308i,1e308i) | BigComplex 1e+308i | nan-nani
mean((1e308,1),(1e308,1)) | (1e+308, 1) | (nan, 1)
median(1.7e308,1.7e308) | BigReal 1.7e+308 | inf
median(1e308,1.7e308) | BigReal 1.35e+308 | inf
var(1e200,-1e200) | BigReal 2e+400 | nan
varp(1e200,-1e200) | BigReal 1e+400 | nan
std(1e200,-1e200) | BigReal 1.4142135623730950488e+200 | nan
var(1e-200,-1e-200) | BigReal 2e-400 | 0
std(1e-200,-1e-200) | BigReal 1.4142135623730950488e-200 | 0
mean(5e-324,0) | BigReal 2.5e-324 | 0
median(5e-324,0) | BigReal 2.5e-324 | 0
mean(5e-324i,0) | BigComplex 2.5e-324i | 0
mean(2,5e-324i) | BigComplex 1+2.5e-324i | 1+0i
mean of nine 5e-324 and eleven 0 | BigReal 2.25e-324 | 0
std(2e-162,-2e-162) | BigReal 2.8284271247461900976e-162 | 3.1434555694052576e-162
sum(1e308,1e308,-1e308,-1e308) | float 0.0 | nan
var(1e308,1e308) | float 0.0 | nan
std(1e308,1e308) | float 0.0 | nan
mean(1e308i,1e308i,-1e308i,-1e308i) | complex 0 | nan+nani
mean((5e-324,1),(0,1)) | (2.5e-324, 1) | (0, 1)
sum(1e-320,1e-320) | BigReal 2e-320 | 1.999977734365366e-320
mean(1e-320,3e-320) | BigReal 2e-320 | 1.999977734365366e-320
sum(1e-320i,1e-320i) | BigComplex 2e-320i, as 1e-320i+1e-320i | 1.999977734365366e-320i
sum(1,1e-308,-1) | BigReal 1e-308 | 1e-308 (0 on the branch before the review)
sum(1e-308,1,-1,1e-308) | BigReal 2e-308 | 2e-308
mean(1,1e-307,-1,0,0,0,0,0,0,0) | BigReal 1e-308 | 1e-308
sum(1e200,1e308,1e308,-1e308,-1e308) | BigReal 1e+200 | nan
sum(1e-320i,1i,-1i) | BigComplex 1e-320i | 1e-320i

A collection's lift of a double:

Input | Expected | Now
--- | --- | ---
[0.1,1e400] | [0.1, 1e+400] | [0.10000000000000000555, 1e+400]
(1e400,0.1) | (1e+400, 0.1) | (1e+400, 0.10000000000000000555)

Unchanged, the guards:

Input | Expected and now
--- | ---
sum(1,2,3) | int 6
sum(9223372036854775807,1,-1) | int 9223372036854775807
mean(1,2) | float 1.5
mean(1,2,4) | float 2.3333333333333335
median(1,2) | float 1.5
median(9007199254740993,9007199254740995,1) | int 9007199254740993
mean(9007199254740993,9007199254740993) | float 9007199254740992.0 (#322)
median(9223372036854775807,9223372036854775805) | float 9.223372036854776e+18 (#322)
var(1,2,3) | float 1.0
mean(1,-1) | float 0.0
sum(0.5,-0.5) | float 0.0
mean((1,1),(-1,1)) | (0.0, 1.0), doubles
var(1.5,1.5,1.5) | float 0.0
var(1.9e-200,1.9e-200,1.9e-200) | float 0.0
min(0,1.5) | float 0.0
median(-0.5,0.5) | float 0.0
max(1e308,1.7e308) | float 1.7e+308
\sum_{n=1}^{3} 9007199254740993 | Rational 27021597764222979
\prod_{n=1}^{30} n | BigReal 2.6525285981219105863630848e+32

## Cost

Measured 2026-12-07, Release builds of master 79d182a and the branch, the aggregation benchmarks' medians (`--benchmark-json`), 1,000,000 items:

- The first design, the rerun in `apply`, reran every ordinary zero in BigReal: `sum`, `mean`, `median` of a zero-mean list 5.5 ms to 234 ms, `var` of a constant list 11 ms to 252 ms.
- With the rerun in the kernels, the 1,000,000-item rows of every op on every input (decimal, int, zero-mean, with-zero, constant, past-2-53), both sides run back to back: x0.92 to x1.06, the band `min` and `max`, whose code did not change, show too.
- The Int64 variance in BigReal for an item past $2^{53}$, the first design, cost 11.1 ms to 154.6 ms (x13.9). The exact Int64 variance: x1.12 on that list and x1.13 on an ordinary Int64 list (2026-12-08, back to back, a band of x0.86 to x1.14 that rows whose code did not change show too).
- The compensated wide sum runs only in the rerun; a BigReal list's `sum` and `mean` stay at master's 1.5 ms for 100,000 items.

## Not in this spec

- An Int64 mean or median past $2^{53}$, and an Int64 past $2^{53}$ beside a double in a list: the nearest double, #322 under #275.
- A list that joins a complex and a BigReal or an Int64 past $2^{53}$ into Complex (`[1e400,0.1i]` is `[inf, 0.1i]`): #323.
- The mean of an Int64 column stays a double: a collection item has no Rational arm.

## Tests

- The value rows, red first, in `tests/py/e2e/test_eval_e2e.py`: an exact BigReal result in `test_bigreal_exact_held_digits` (an exact `Decimal` comparison of its held digits), an irrational one (`std`) in `test_bigreal_close_results`, a BigComplex result by its text, a Point and a list by the result line's text, the guards in the golden table, green before and after.
- The closed-form rows go through the same tests; the iterated op is written in LaTeX there, as it has no other form.
- Native unit tests where a layer is tested alone: the Int64 branches in `src/native/tests/unit/test_statistic.cpp`, a reduction past double's range and a zero through `apply` in `src/native/tests/unit/test_eval.cpp` (rows of `range_promotion_value_cases`), a double joining a BigReal in `src/native/tests/unit/test_collection.cpp` (its value, beside the existing row that reads only the arm).
- Two native rows pin today's arm and change with the closed-form decision, in the commit of its fix: `closed_forms :: value_from_big_rational lattice` (`test_eval.cpp:2178`), where a value past int64 is a double, "the calc's overflow convention", and `closed form :: is cap-exempt` (`\sum_{n=1}^{54000000} (n^{2} - 3n)`, `Arm::Double`). Both become a BigReal, as `+` and the brute force loop give it.
- A findings entry records why a reduction did not widen and the two lifts of a double, `docs/superpowers/findings/`.

## Comparison with master

Before the branch is merged it is compared with master 79d182a, and the results go into the PR:

- Precision: the inputs of this spec's Cases tables and the statistic and iterated rows of `test_eval_e2e.py` are saved as one table on master (`scripts/probe layers --src` of a master build: the `binding` row is the evaluated value, the `written` row the result line's text) and one on the branch, and `scripts/probe grade old new` lists every row that changed. Every changed row is a row of the Cases above; any other change is a regression and stops the merge.
- Performance: `test_collection_aggregation_hot` and `test_collection_aggregation_assign` (`tests/benchmark/perf/test_collection_pipeline.py`) run on master and on the branch. They reduce lists of doubles with `mean`, `median` and `max`, the path every user list takes; the branch adds one range test per reduction there. `sum`, `min` and `var` join `AGG_OPS`, and five inputs join every tier up to 1,000,000 items: Int64 values (the sum's new comparison and the variance's `double_holds` per item), Int64 values past $2^{53}$ (the BigReal variance), and three lists whose result is a double 0 (zero-mean, one starting at 0.0, a constant one), so each cost is measured, not assumed. Both sides are Release builds; master's is built from an export of 79d182a outside the checkout.
