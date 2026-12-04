# Boost 1.90 keeps the last limb of a cpp_dec_float product

## 2026-12-02: four tests red after the update to Boost 1.90 (fix/log-near-one, master e0c7c67 the same)

`boost-devel-1.90.0` was installed on the development machine on 2026-12-02 11:18; CI runs ubuntu-24.04 with Boost 1.83 and is green. After the update four tests are red locally, on master too:

| Test | Expected | Got on 1.90 |
|---|---|---|
| native apply :: pow(int64 min, -1) is exact in BigReal | -1.08420217248550443400745280086994171142578125e-19 | -1.0842021724855044340074528008699417114257812500000000000000000000000000001336e-19 |
| e2e held digits int64-max-imaginary-literal | 9223372036854775807i | 9223372036854775807.00000000000000000000000000000000000000000000000000000572i |
| e2e held digits int64-max-plus-i | 9223372036854775807+i | 9223372036854775807.00000000000000000000000000000000000000000000000000000572+i |
| e2e held digits int-past-2-53-plus-half-i | 9007199254740993+0.5i | 9007199254740993+0.500000000000000000000000000000000000000000000000000000000000000000000000062i |

The noise is past the 50 digits of BigReal, in its guard digits, which the shown text prints.

Cause, by throwaway programs against the Boost.Multiprecision sources of the tags `boost-1.83.0` and `boost-1.90.0` (`g++ -std=c++20 -O1`, the rest of Boost 1.90):

- `cpp_dec_float` division is the inverse (Newton) times the dividend, so an exact quotient carries noise in the last limb: `1/2^40` is `9.094947017729282379150390625e-13` on 1.83 and `9.094947017729282379150390625000000000000000000000000000000000000000000008037e-13` on 1.90.
- Converting `cpp_bin_float_50` to `cpp_dec_float` goes through the same arithmetic: `dec(bin(0.5))` is `0.5` on 1.83 and `0.50000000000000000000000000000000000000000000000000000000000000000000000006161212` on 1.90; `dec(bin(3))` `3.000000000000000000000000000000000000000000000000000000000000000000000001`.
- With only `cpp_dec_float.hpp` taken from 1.83, every value is clean. Within it, the change is the copy of the product's limbs in the three multiply paths: 1.83 copies `[1, min(prec_elems_for_multiply + 1, elem_number))`, one limb short, 1.90 copies `1 + min(prec_elems_for_multiply, elem_number)` limbs. Putting the 1.83 bound back in the 1.90 header alone makes all four values exact again (`1/3*3` shows 72 digits on 1.83, 80 on 1.90).

So 1.83 dropped the last limb of every product, which hid the inverse's noise; 1.90 keeps it. Not related to the `eval_fmod` post-condition fix (`detail/default_ops.hpp`): the cause is in `cpp_dec_float.hpp` alone.

## 2026-12-02: the change is intended upstream

- The bound was changed by boostorg/multiprecision commit `19910ae9` "Reduce truncation in dec_float multiplication" (PR 585, merged 2024-01-19), first in Boost 1.85, not 1.90. It answers a report in the open upstream issue 368 ("Wrong division result with cpp_dec_float", 2021) that 1.82 kept one decimal place fewer than 1.72: 1.83's short copy was itself the regression, and 585 put the limb back.
- `cpp_dec_float` does not round and divides through the inverse; upstream keeps 368 open as an enhancement, low priority ("trivial rounding on floor and ceil" the next step). So the noise is the documented behaviour, not a new bug, and an upstream report would repeat 368.
- On the raw type the kept limb does reach integer results (throwaway `t.cpp`, 1.83 then 1.90): `ceil(2^63/2^40)` `8388608` then `8388609`; `trunc(10/(1/2^40))` `10995116277760` then `10995116277759`; `fmod(1, 1/2^40)` `0` then `9.094947017729282379150390625e-13`. `ceil(69000/184)` is `375` on both.
- TCalc's own ops on the same values are right on 1.90 (`scripts/native_probe apply`): `÷ big:9223372036854775808 int:1099511627776` `8388608`, `mod` of the same `0`, `÷ int:1 big:9223372036854775808` `1.08420217248550443400745280086994171142578125e-19`, `intdiv big:10 big:9.094947017729282379150390625e-13` `1.099511627776e+13`. Only five cases; no sweep was run.

## 2026-12-02: TCalc sweep, Boost 1.83 headers against 1.90 (#303)

The same commit built twice: the system Boost 1.90, and a separate worktree with `-DCMAKE_CXX_FLAGS="-isystem <boost_1_83_0>"` (the whole 1.83 header tree, not only Multiprecision; its native tests all pass, 13269). Cases through `scripts/probe eval` and `layers`, graded against the exact value with a throwaway script.

- 6732 exact quotients of `2^63`, `2^64`, `2^65`, `2^70`, `10^20`, `3*10^19`, `3^40`, `3*2^63`, `10^25`, `12*10^18` by their power-of-two, -ten and -three divisors, under `⌊`, `⌈`, `trunc`, `mod`, `intdiv`, `gcd`, `!`, `Γ`, `nCr`, `⁻¹`, `√(x²)`: 780 rows differ, all in the held digits only (617 `⁻¹`, 163 `√(x²)`); the result line text is the same.
- 10140 integer reads of those 780 noisy values: only `x-⌊x⌋` differs (780 rows), `0` on 1.83 and a value like `1.074218e-58` on 1.90.
- 7284 expressions with an exact value (`⁻¹`, `⁻¹⁻¹`, `1÷(1÷x)`, `√(x²)`, each also minus its exact value): 1.83 479 wrong, 1.90 1120 wrong; 698 wrong on 1.90 only, 422 on both, 57 on 1.83 only. The wrong rows are the subtractions, which show the guard digits as the result (`(1024÷9223372036854775808)⁻¹-9007199254740992` is `3.7435547e-57` on 1.90, `0` on 1.83).
- 8056 expressions of 12 shapes over the 698 values wrong on 1.90 only (`x-q`, `1÷(x-q)`, `√(x-q)`, `⌈(x-q)`, `⌊(x-q)`, `x-⌊x`, `x÷q-1`, `ln(x÷q)`, `mod(x,q)`, `intdiv(x,q)`, `(x-q)^0`, `10^(x-q)`): 4332 right on 1.83 and wrong on 1.90. Every `1÷(x-q)` is a number instead of the Math error (`1÷(((1024÷9223372036854775808)⁻¹)-9007199254740992)` `2.6712578822475867656e+56`), every `√(x-q)` is past 0 (`6.1184595283453497728e-29`), 575 `⌈(x-q)` are `1` and 123 `⌊(x-q)` `-1` instead of `0`. The `10^(x-q)` rows show `3.7435547e-57` in the `layers` written row against an eval value of `1.000...0086`; not looked into.
- Wrong on both, by cause: the division noise of this subject where 1.83's short copy did not hide it (`1÷67108864`, `1÷3.125e23`, the literal `0.00000762939453125` read as `1/131072`); a repeating quotient no 50-digit decimal holds (`131072÷12000000000000000000`, `1÷5859375000000000`); Boost's square root, which does not round either and did not change (`√((9223372036854775808÷1024)²)` is `...0001` past the integer on both).

## 2026-12-03, master f4fbc2d vs wt183 e4cc7e6: additional ops bypassing checked_div and BigComplex formatting (#303)

Code audit of raw BigReal divisions, negative integer powers, roots and `decimal_text(BigComplex)`, probed on both Boost 1.90 (`master f4fbc2d`) and Boost 1.83 (`wt183 e4cc7e6`, identical `src/native/lib/`):

- Tier 1 (exact on 1.83, wrong on 1.90): `(1÷(2^{63}))-(2^{63})^{-1}` (`0` vs `-1.336e-92`, `pow(-1)`), `(5^{20})^{-2}-(1÷(5^{40}))` (`0` vs `1.666e-101`, `pow(-2)`), `(2^{63})⌄(-1)-(1÷2^{63})` (`0` vs `7.2369e-92`, `newton_root(x,-1)`), `((1/2^{40})²)⌄2-(1/2^{40})` (`0` vs `1e-88`, `to_big(Rational)`), and `BigComplex` held digits (`3+10^{20}i`, `10^{30}+3i`, `1/2+9007199254740993i`, `9223372036854775807+0.5i`: all exact on 1.83, noisy on 1.90 through `decimal_text(BigComplex)` converting `cpp_bin_float_50` to `BigReal`).
- Tier 2 (wrong on both, value shifted by the kept limb): `var([10^{20},10^{20},10^{20}])` (`1.5e-104` vs `1.5e-112`), `var([3^{40},3^{40},3^{40}])` (`2.217984e-106` vs `1.5e-112`), `var([10^{20},10^{20}+3,10^{20}+6,10^{20}+9])-15` (`-1.5e-71` vs `-1e-72`), `mean([10^{20},10^{20},10^{20}])-10^{20}` (`-1e-52` vs `-1e-56`), `√((2^{63})²)-2^{63}` (`-2.941e-52` vs `1e-56`), `√((1/2^{40})²)-(1/2^{40})` (`1.34e-85` vs `1e-88`), `³√((10^{20})³)-10^{20}` (`-2.19343664e-48` vs `1.189e-53`), `³√((2^{30})³)-2^{30}` (`1.747305e-58` vs `3e-64`), `1÷(1÷(3*10^{20}))-3*10^{20}` (`3e-48` vs `3e-52`), `1÷(1÷(7*10^{20}))-7*10^{20}` (`1.4e-47` vs `7e-52`).

## 2026-12-04, fix/boost-190-guard-limb: verified fix on Boost 1.90 vs Boost 1.83 (#303)

- Note on the 2026-12-02 `10^(x-q)` row above: `10^(...)` without braces parses as `10^{} * (...) = 1 * (x-q)` (`fold_script` requires `10^{...}`).
- Hoisted shared `kBigRealRightDigits` (62), `round_bigreal`, `snap_integer` (via `scalbn`), and `checked_div` (`c * b == a`, then `s = snap_integer(q)` only when `s != q && (q * b != a || b != round_bigreal(b))` so exact >62-digit dividends like `(3*10^71+1)/10^71`, `(1+10^{-63})/1`, and `(2*10^{62}+1)/2` stay intact while cut repeating divisors like `1÷(1÷6e18)` snap to exact integers) into `src/native/lib/value.hpp` and routed `to_big(Rational)`, `Calculator::pow(BigReal, negative integer)`, `Calculator::sqrt`, `Calculator::cbrt`, `Calculator::log(BigReal, BigReal)`, `Calculator::root`, `statistic.cpp` (`mean`, `median`, `var`), and `closed_forms.cpp` (`big_pow`, `geometric_closed`, `cpp_rat_to_big`) through them.
- Refactored `decimal_text(BigComplex, int)` to format `cpp_bin_float_50` components directly via `detail::format_float` (normalizing `-0` to `"0"` and preserving non-finite strings) instead of converting through `BigReal`.
- Verified on Boost 1.90: `make native-test` (13,278 passed, 0 warnings), `pytest tests/py/e2e/test_eval_e2e.py` (914 passed, 0 xfail), and `scripts/probe eval ... --only eval --vs <wt183/src>` across all 12 Tier 1 and Tier 2 cases: all 8 Tier 1 cases match Boost 1.83 (`0` / exact held digits) and all 4 Tier 2 cases improve from Boost 1.83's noisy residuals to exact `0`.
