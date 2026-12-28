# Four bugs of sums: powers of e, infinite powers, whole limits, a periodic zero

Issues #315, #360, #363 and #366, milestone "First release", on the branch `fix/closed-form-sums` after #368. "Master" is `2a3f2d2`.

## The bugs

| Issue | Input | Expected | Master |
| --- | --- | --- | --- |
| #315 | \sum_{n=1}^{100} e^{n} | 4.252538703689276e+43 | 4.252538703689254e+43 |
| #315 | \sum_{n=1}^{100} e^{n/2} | 1.3176898420599868e+22 | 1.3176898420599907e+22 |
| none yet | \sum_{n=1}^{1000} (1+1e-10)^{n} | 1000.00005005 | 1000.000048849809 |
| none yet | \sum_{n=1}^{1000} e^{n/10^{10}} | 1000.0000500500016 | 1000.000048849809 |
| #360 | \sum_{n=9223372036854775806}^{9223372036854775807} 2^{n} | inf | nan |
| #360 | \sum_{n=-9223372036854775807}^{-9223372036854775806} (1/2)^{n} | inf | nan |
| #363 | \sum_{n=1}^{10^{4933}} n | needs multiprecision mode | Sum limits must be whole numbers. |
| #363 | \sum_{n=1}^{1e20*1.5} 1 | 150000000000000000000 | Sum limits must be whole numbers. |
| #366 | \sum_{n=1}^{14000000000000} cos(2*π/7*n^{5}) | 0 | -0.0006661338147750939 |

The two rows with no issue were found while the cause of #315 was looked for. They lose the digits from the 9th on, more than any row of #315.

## Causes

- **#315.** `exponential_term` turns `e^{n}` into a ratio, the double e, and `geometric_sum` raises that double to the limit. The rounding of e is multiplied by the limit. The loop computes `e^{n}` with `exp`.
- **A ratio near 1.** `geometric_sum` divides by `r - 1` and takes `r*r^{b} - r^{a}`. Both are differences of nearly equal numbers.
- **#360.** The same difference with both powers infinite is `inf - inf`.
- **#363.** `require_integer` reads a BigReal limit only within int64. A larger whole one falls through to the check for a fraction.
- **#366.** The terms of a period add up to 0 without being pairs of opposites. Added as doubles they leave about 1e-16, which is multiplied by the number of periods.

## Design

### 1. A geometric sum with a ratio that is no exact number (#315, ratios near 1)

Today one function serves exact ratios and rounded ones. The exact ones keep it: their powers are whole numbers, fractions or BigReal values with digits to spare. A rounded ratio gets its own formula, `real_geometric_sum`:

- The largest term goes out front, so two huge powers are never subtracted. Which term that is comes from the logarithm of the ratio: `e^{1/10^{18}}` rounds to 1 and still grows.
- What is left is `1 + q + ... + q^{N-1}` with `|q|` at most 1, `(1 - q^{N})/(1 - q)`. `expm1` of the logarithm keeps the digits of both differences when q is near 1. A logarithm of 0 is N terms of 1, or 0 or 1 for a ratio of -1.
- It is computed in BigReal, from the number a double ratio holds and not from the decimal it prints as (`(1+1e-10)^{n}`). A front that is a double takes it as a double, so the sum shows no digits its terms do not have. The sign of the ratio is read from the same BigReal, so a negative whole ratio past int64 is negative too (`(-10^{20})^{n}*e^{n}`).

A power of e keeps its exponent: the ratio of a geometric term is `r*e^{k}`, and `k` is kept in `ClosedTerm::poly`, which a geometric term leaves empty today and a sine already uses for its argument. Products and quotients of two such terms add and subtract it, and each power goes through `exp`, as in the loop.

### 2. Two infinite powers (#360)

An exact ratio whose last power is infinite gives that power times the coefficient: `(-2)^{n}` up to `9223372036854775807` is `-inf`, as the power is. Only then can both powers be infinite and their difference nan.

### 3. A whole limit in BigReal (#363)

For a BigReal limit `require_integer` asks `whole_magnitude`. Past the 72 digits a BigReal holds (`past_exact_digits`) nothing says whether it is whole, `10^{100}/3` for one, and `whole_magnitude` raises "needs multiprecision mode", as gcd and the others do; `10^{4933}`, past the integers' bound, is such a value too. A whole one becomes an integer through `whole_of`. A limit that is not whole keeps its message. There is no check of how large a limit is: a loop that cannot finish ends at the deadline.

### 4. A period that sums to exactly 0 (#366)

`vanishes` answers without rounding. The terms of a period are powers of one root of unity. For each prime p of its order the p powers that are evenly spaced add up to 0, and there is no other relation between them. Writing one of each such p through the others leaves powers that are independent, so the period is 0 exactly when no term is left.

It is asked only when the period comes out inexact and under `1e-6`. The rounding of a period of up to 4096 terms is far below that, so no zero is missed, and other sums pay nothing. The size alone is no answer: `cos(2*π/9*n^{3}+500000001*π/1000000000)` has a period of about `-2.4e-8`. The powers are counted unsigned: the order fits int64, and a step past it does not.

The terms of a period are prepared once and handed to the sine sum, the cosine sum and the test. They are whole numbers, steps of a common fraction of a turn, modulo two turns. Until now each term was a fraction of big integers, reduced at every step, and that was most of the time of a periodic sum.

## Decisions for the human agent

1. The message of #363 is "needs multiprecision mode" where a BigReal has no digits left to say whether the limit is whole. A check of the limit's size was turned down by the human agent: the deadline does that.
2. The ratios near 1 are fixed here with #315, since they are the same formula. They have no issue yet.
3. All four on this branch.

## Out of scope

- #338, a multiple of `π` past int64, and #302, the rounding of a sum added term by term.
- A tail of a period, whose rounding is not multiplied by anything.
- The 1 to 2 ulp differences of #275, and the rounding of a double ratio itself: `√(2)` is `1.4142135623730951`, and its powers carry that.
- The sign of a power of a negative base with a huge exponent (#337), which a sum of such powers shows too.

## Measured on a copy

- Tests: 14168 native and 1500 end to end, all green, with no row changed.
- `vanishes` against sums of the same periods at 60 digits: 1500 random periods, 735 of them exactly 0, no wrong answer.
- Sweeps against the loop, 211120 sums: 58 with another value, the same as before the change.

Times are for the whole sum, Release, in ms:

| Input | master | design |
| --- | --- | --- |
| \sum_{n=1}^{1000} (√(2))^{n} | 0.0067 | 0.0066 |
| \sum_{n=1}^{1000} e^{n/100} | 0.0036 | 0.0037 |
| \sum_{n=1}^{1000} 3*2^{n} | 0.0085 | 0.0088 |
| \sum_{n=1}^{2000} e^{n} | 0.0070 | 0.015 |
| \sum_{n=1}^{2000} π^{n} | 0.0072 | 0.0053 |
| \sum_{n=1}^{14000} cos(2*π/7*n^{5}) | 0.023 | 0.015 |
| \sum_{n=1}^{100000} sin(π*n^{2}/2039+1) | 7.7 | 1.6 |
| \sum_{n=1}^{4094000000} cos(2*π/2047*n^{5}) | 5.0 | 2.0 |
| \sum_{a=1}^{1000} \sum_{b=1}^{3} a*e^{b} | 3.6 | 3.4 |
| \sum_{a=1}^{1000} \sum_{b=1}^{3} a*2^{b} | 4.7 | 4.7 |

`cos(2*π/2047*n^{5})` is exactly 0 and master gives a rounding residue.

## Turned down

- Choosing the largest term by the ratio itself. It rounds to 1 for a ratio near 1, and the sum came out infinite.
- A field of its own for the exponent of e in `ClosedTerm`. It made every term larger, and 1000 inner sums took 0.5 ms more.
- A factor in BigReal for a ratio that is a double. Its logarithm costs 50 us, for digits the ratio does not have.
