# Precision of the closed forms

## BigReal, double or no type handling at all (2026-12-29, on `04c9df0`)

Since `04c9df0` a closed form computes in BigReal and rounds the finished value, and one inside a brute loop stays in double. Three simpler designs were built on copies and measured, to see how much code the type handling costs.

- A: a closed form is always in BigReal, inside a loop too, and a finite inexact result becomes a double.
- A3: A with one sine for each angle, and BigReal kept where a limit or a coefficient is past a double.
- B: the evaluator's ordinary ops, no conversion and no forced type.

| | 04c9df0 | A | A3 | B |
|---|---|---|---|---|
| lines of closed_forms.cpp | 1426 | 1387 | 1400 | 1339 |
| over 1 ulp, of 112 sums | 0 | 0 | 0 | 69 |
| over 1 ulp, of 60 periodic sums | 0 | 0 | 0 | 38 |
| changed rows, end to end | 0 | 42 | 13 | 43 |
| 1000 inner sums sin((√3)*m+n), ms | 15.3 | 150 | 73 | 14.6 |
| 1000 inner sums sin(m), ms | 2.8 | 46 | 46 | 2.8 |
| 1000 inner sums e^{n/a}, ms | 27.5 | 36.6 | 33.0 | 4.2 |
| ln(1)/(2*n-3)^{20} over 3 terms, ms | 1.80 | 0.90 | 0.90 | 0.91 |

```bash
scripts/native_probe eval --unit RAD --time 5 '\sum_{n=1}^{1000} (\sum_{m=1}^{10} sin((√3)*m+n)+max(n,2))'
```

- None was taken. The type handling is about 3 % of the file: its size comes from recognizing the body, not from the formulas. A sine in BigReal takes about 13 us, so a closed form inside a loop costs 5 to 16 times more, and B misses 1 ulp in 107 of 172 sums.
- A binary BigReal does not help: `cpp_bin_float_50` takes 9 us for a sine.
- What was taken is the part that costs no time: one walk of the body (below).

## The two walks (2026-12-29)

`04c9df0` walked the body in double, for the constants of the loop and the type of the result, and again in BigReal, for the value. The first walk evaluated an inner sum in double, so `\sum_{n=1}^{3} n*(\sum_{m=1}^{10^{16}} sin((√2)*m))` said "needs multiprecision mode" where the inner sum alone has a value. The search for zeros ran twice too.

One walk in BigReal is enough: the type is the one the loop's last term has, evaluated once, and a loop evaluates its constants when it first meets them.

- The first try lost nine zeros of 3225 sums. In `(1e-1*n-6e-1)*(1e-1*n-7e-1)*(1e-1*n-8e-1)` the zeros 6, 7 and 8 are in a row and only 8 is a zero in double. A sign change is found at the first one, and one neighbor on each side does not reach 8. The walk in double had found it through its own rounding. The search now takes as many neighbors as the degree.
- A list constant (`sum[ln(5),5]`) kept BigReal items for the loop until every constant that is no double and no exact number was dropped.

## A constant after a part with no closed form (2026-12-29)

A constant was kept only when it stood before the first part with no closed form, so the order of a product decided both the time and the digits.

| Input | before | now |
|---|---|---|
| \sum_{n=1}^{1000} (\sum_{m=1}^{1000} tan(m))*tan(n) | 1.0 ms | 1.0 ms |
| \sum_{n=1}^{1000} tan(n)*(\sum_{m=1}^{1000} tan(m)) | 346 ms | 0.94 ms |

A constant inside a call that reads the variable (`max(n,\sum_{m=1}^{1000} tan(m))`) is still evaluated for each term.

## A field in the constant table slows the tokenizer (2026-12-29)

`ConstSpec` had a BigReal beside the double of `π`, `e`, `φ`, `τ` and `ℏ`. The tokenizer scans the rows of that table, and longer rows cost it 11 to 28 % on a list of numbers: 1.86 to 2.08 ms and more for 188891 characters. The five values are in `eval.cpp` now, and the time is master's again.

A benchmark that changes with the order of the tests is not always noise in the code. `mean` over a list past 2^53 took 57 ms on master and 91 on the branch in a whole run, and 91 on both in a process of its own: the vector it lifts is mapped anew each time until malloc raises its threshold. With `MALLOC_MMAP_THRESHOLD_` and `MALLOC_TRIM_THRESHOLD_` set high both take 57.

## Boost in place of code by hand (Boost 1.90, 2026-12-29)

- `boost::math::bernoulli_b2n` does not compile for `cpp_rational`, and in BigReal it is rounded. The table of exact values stays.
- `boost::multiprecision::pow` does not compile for `cpp_rational`, so `rat_pow` stays. For `cpp_int` it does, and `S_k` uses it.
- `chebyshev_clenshaw_recurrence` has no sine form and wants a dense vector.
- `boost::math::tools::polynomial` compiles only with a wrapper of about 12 operators around `Scalar`, and drops the typed zero the tests ask for.
- BigReal's `log` is right to 50 digits, not to the 72 the type holds: a sum of three `sin(ln(3)*n)` is 0.0001 ulp off at n near `10^{30}` and 0.003 at `10^{32}`, where `√2` is off by 1e-25. The angle limit of a closed form, 2.2e33, comes from that.
