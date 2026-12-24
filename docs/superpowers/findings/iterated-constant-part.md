# Constant parts of an iterated body

## A trig argument was called linear from three samples (#364, 2026-12-24, `7a91c2d` against `3c3e47a`)

`trig_arg_phi` evaluated the argument at n = 0, 1 and 2 and took it as `k n + phi` when the three were in line. `mod(n,5)`, `intdiv(n,3)`, `min(n,5)` and `n^{3}-3*n^{2}` pass that test and are not linear; `n^{2}/10^{10}` passes it because the curve is under the tolerance.

The samples did a second job: they were the only reader of a constant the walk has no rule for, so `sin(√(2)*n)`, `sin(nCr(5,2)*n)` and `sin(ln(5)*n+1)` closed through them. Deleting the samples alone would send those to the brute loop. `classify_walk` now asks the evaluator for a part that does not read the loop variable (`constant_part`) and keeps its value as a constant, and the angle is the polynomial the walk read.

```bash
scripts/native_probe eval --unit RAD '\sum_{n=1}^{10} sin(mod(n,5))'
```

- `sin(mod(n,5))` over 1..10: `1.4111883712180104` before, `2.2701718487710343` now, the same as python-flint.
- `\sum_{n=1}^{100000000} √(2)*n` closes now; it ran term by term before.
- `sin(π)`, `cos(π/2)`, `sin(180)` in degrees and `sin(200)` in grads as a whole body are an exact `0` now, whatever the range (#361): the evaluator gives the constant its exact value before the trig sum sees it. Over 1..9223372036854775807 they were `1129.5373042279405`, `564.7686521139702`, `1129.5373042279405` and `-2966.4626957720598`.

## What the folding broke on the way

Sweeps of bodies against `7a91c2d` and `--no-closed-forms`, and a Gemini review, found shapes no test held. Folding sent new inputs to paths that were already wrong for others.

- A geometric sum with a double ratio was `inf` past double's range: `\sum_{n=1}^{1000} π^{n}` on master, and `\sum_{n=1}^{3000} (√(2))^{n}` once `√(2)` folds. A first fix that looked only for `inf` missed the other end: `\sum_{n=3000}^{3005} (√(2))^{-n}` gave `-0.0`. Every step goes through `apply`, which leaves double for BigReal at either end. The two paths agree to about `2e-13`, not to 50 digits, because the ratio is a double.
- A geometric product with a fraction in front left the integers: `\prod_{n=1}^{30} 1/2*2^{n}` was a BigReal, and `(2)⁻¹*2^{n}` became one. It is computed as one fraction within `kMaxIntBits` now, so a whole result stays a BigInt.

## What must not be removed

- The branch past `kMaxDegree` in `whole_power` and the factorial arm look dead after the folding, since the evaluator reads `2^{64}` and `5!` too. They are not: `scalar_of_tokens` walks without a calculator, and `cos(2^{30}*π)`, `sin(2^{62}*π)` and `cos(20!*π)` lose their exact value without them.
- The `r == 0` decline in `ct_geo`: a product adds its exponents up, so without it `\prod_{n=-2}^{2} 0^{n}` is `1` and `\prod_{n=-3}^{-1} 0^{n}` a raw division error, where the loop raises Math error. A sum no longer needs it.
- `TablesScope off` around `try_closed_form` is still needed: the constant part is evaluated from a row the walk frees. Without it 361 of 700 nested sums were wrong, `\sum_{n=1}^{3} (max(n,2)+\sum_{m=1}^{4} sin(√(2+1)*m)+\sum_{m=1}^{4} sin(√(3+4)*m))` among them (`5.982365894647673` for `7.3159190802141225`). The older case, `sin(0.5m)` beside `cos(1.5m)`, no longer reaches it.

## One geometric sum instead of two (2026-12-24, on `be28562`)

`geometric_sum_exact` powered, multiplied and divided by hand beside `apply`, and left the integers past its own 62 bits: `\sum_{n=1}^{300} 2^{n}` was `4.07407195266897217253689137681875632210293678733187250127228089870876259952e+90`, a BigReal, where term by term is the exact BigInt. One `geometric_sum` through `apply` replaces it and `geometric_sum_real`.

- 1564 expressions against `be28562`: 1302 the same, none further from the term by term value, 83 now of its type.
- Cost, one run each, `native_probe eval --time 5000`: `\sum_{n=1}^{50} 2^{n}` 3.6 to 3.8 us, `\sum_{n=1}^{10^{6}} (1/2)^{n}` 7.2 to 11.4 us, `\sum_{n=1}^{16000} 2^{n}` 4.7 to 19.7 us.
- #360 (`nan` when both end powers pass BigReal's range) is not touched by it.

## A period's rounding residue was multiplied by the periods (#362, 2026-12-24, on `f3a0eae`)

One period of a trig sum was folded in double, left about 1e-16 where the terms sum to 0, and was multiplied by the number of whole periods: `\sum_{n=1}^{9223372036854775806} sin(π*n+1)` was `512.0`. The issue names an inexact phase. An exact phase had the same residue when the period's terms are not pairwise opposites, so `canonical_half_turn` cannot cancel them: `\sum_{n=1}^{14000000000000} cos(2*π/7*n)` was `-0.0004440892098500626`. Two fixes, since each leaves rows the other mends:

- An inexact phase joins the exact sums of the bare argument by the angle-sum identity (`trig_at`, `angle_sum`), instead of being added to every term. It alone mends `sin(π*n^{2}+1)`. A phase whose denominator does not fit int64 beside the period takes the same path, so the period's sum cannot fail any more.
- A linear argument whose slope is not whole turns sums to 0 over a whole period (roots of unity), so that period is not summed. It alone mends the exact phases.

3024 sums (sin and cos, three units, degrees 1 to 3, seven phases) against `--no-closed-forms`: the largest difference went from `157` to `8.6e-12`, and the 32 rows past `1e-12` that were looked at are the loop's own rounding.

Time, Release `native_probe eval --time 100`, one run, before and after: `\sum_{n=1}^{1000000} sin(π/50*n+1)` 49 and 4 us, `sin(π/50*n^{2}+1)` 64 and 114 us, `sin(π/2039*n^{2}+1)` (near the period cap) 3.3 and 6.2 ms.

Still open (#366): a higher degree whose period runs through every residue sums to 0 without opposite terms, and keeps the residue. `\sum_{n=1}^{14000000000000} cos(2*π/7*n^{5})` is `-0.0006661338147750939` and `\sum_{n=1}^{22000000000000} cos(2*π/11*n^{3})` is `0.0008881784197001252`, both `0`.

## A Scalar kept its inexact factor in a double (2026-12-24, on `9c28d33`)

Once `constant_part` read constants such as `√(2)`, bodies that the loop used to answer closed, and the closed form cut their values to `Scalar::real`, a `double`. The evaluator is in BigReal for the same values. Right on `7a91c2d`, wrong on `9c28d33`: `\sum_{n=1}^{3} n*(1e-200*1e-200)` was `0` for `6e-400`, `\sum_{n=1}^{3} sqrt(2)*cos(n+sqrt(2)+10^{20})` was `0.791` for `-2.676`, `\sum_{n=1}^{3} e^{700}*n*π^{10}` was `inf` for `5.69885e309`. No test had a constant factor or a phase of that size.

- `real` is a `std::optional<Value>` now, empty while there is no inexact factor, and `scalar_mul`, `scalar_div`, `scalar_add` and `scalar_eval` step through `apply`, so a factor leaves double where the evaluator does. `sizeof(Scalar)` went from 112 to 256 bytes. A plain `Value` holding `1.0` cost about 130 ns more per coefficient product: each `1*1` went through `apply` (68 ns, 17 in the kernel) and each zero check built a `BigReal(0)`.
- Tried and taken out: range checks on the result of each `Scalar` step, and an int64 limit in `scalar_add`. The first did not see lost digits, and the second sent five sums over $10^{13}$ terms back to the loop, into the time limit, `\sum_{n=1}^{10^{13}} (n+π+10^{20})` among them.
- `kTrigDegenerateEps` took a small slope for a full turn: `\sum_{n=1}^{3} 2*sin(sqrt(2)*1e-10*n)` was `0.0`, on `7a91c2d` too. It is measured against the slope while the slope is small.

Time, Release `native_probe eval --time`, one run, before and after: `\sum_{n=1}^{100} (n^{2}+n+41)^{12}` 311 and 316 us (354 with the plain `Value`), `(√(2)*n+π)^{12}` 100 and 122 us, `sin(sqrt(2)*n+1)` 5.4 and 8.1 us. The last is the phase joined by the angle sum, which is what makes `\sum_{n=1}^{3} sin(sqrt(2)*n+10^{17}+1)` `1.20788956041928` where `9c28d33` gave `-0.609` and the loop gives `-1.394`.

## Asking the evaluator whether a part reads the variable (2026-12-24, on `7a71c81`, not kept)

A part is a constant when it does not read the loop's variable. `reads_var` looked through the part's tokens again for that; `classify_walk` now carries the answer itself, and only looks (`look`) into a row under an op with no rule. Tried first: evaluate the part once with the variable bound to the first limit, and have the variable store say whether it was read. All tests and two sweeps stayed green, and it is not usable:

- A part that does read the variable is evaluated for nothing, once at each level that has no rule, and nested sums multiply it. Release `native_probe eval --time`: `\sum_{a=1}^{2} sin(sin(sin(\sum_{b=1}^{2} sin(sin(sin(\sum_{m=1}^{2000} tan(a*b*m)))))))` went from 20 to 179 ms, and `\sum_{a=1}^{10} \sum_{b=1}^{10} \sum_{m=1}^{10} tan(a*b*m)` from 2.5 to 4.0 ms.
- `sin` and `cos` have to be classified before they are evaluated: `\sum_{n=10^{400}}^{10^{400}+3} sin(π*n+1)` raised the multiprecision error for `0`. No test had that row.
