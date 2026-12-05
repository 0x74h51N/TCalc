# A power of e

## 2026-12-02, master e0c7c67: every power of e reads e as a double (#241)

The constant `e` is a double, `0x1.5bf0a8b145769p+1`, below $e$ by about $1.45 \times 10^{-16}$, relative $5.32 \times 10^{-17}$ ($8.66 \times 10^{-17}$ once lifted to BigReal or BigComplex from its shortest decimal `2.718281828459045`; `scripts/probe ref "(e - arb(2.718281828459045))/e" "(e - arb('2.718281828459045'))/e"`, 2026-12-05). Every op that takes it as a base gets that double, and a power multiplies the relative error by the exponent. `exact.cpp` is the only code that knows `e` (`log_of_base`, for `e^{ln u}`); no op row, arm or promotion rule is specific to it.

Which op each form reaches (`scripts/probe layers FORM`, and `scripts/probe editor "" --step text:e --step key:NAME` for what the keypad writes):

- `e^{x}`, `(e)^{x}`: Pow, a latex token (the tokenizer has no flat form for `^`). The POW key writes `e^{}`.
- `(e)⌄(n)`, `e⌄n`: Root as a binary op (`OpId::Root`). The ROOT keypad key inserts the LaTeX root widget (`OpId::Root`, empty degree defaults to `2`).
- `e²`, `e³`, `e⁻¹`: Sqr, Cube and Recip, postfix ops after the `e` token. The keys write them so.
- `√e`, `√(e)`, `sqrt(e)`: Sqrt, the prefix op or one-argument call (`OpId::Sqrt`). The SQRT key after `e` writes `e√(`, before it `√(e`.
- `³√e`, `³√(e)`, `cbrt(e)`: Cbrt, the prefix op or one-argument call (`OpId::Cbrt`, shifted SQRT key `³√x`).
- `e^70` or `e^(70)` as plain text: `e^{}` then `70`, multiplied: `70.0`. Typed key by key it is `e^{70}`.
- `pow(e,70)`: `pow` is an alias, not a call function: `Pop operand, not operand in stack.`

The error today and through `exp`, graded by python-flint at 80 digits (`scripts/probe eval FORM --unit RAD --ref`):

| Input | Expected | Today | Error | Through exp | Error |
|---|---|---|---|---|---|
| e^{10} | 22026.465794806718 | 22026.465794806703 | 4 ulp | 22026.465794806718 | 0 ulp |
| e^{70} | 2.515438670919167e+30 | 2.5154386709191576e+30 | 33 ulp | 2.515438670919167e+30 | 0 ulp |
| e^{100} | 2.6881171418161356e+43 | 2.6881171418161212e+43 | 29 ulp | 2.6881171418161356e+43 | 0 ulp |
| e^{700} | 1.0142320547350045e+304 | 1.0142320547349667e+304 | 310 ulp | 1.0142320547350045e+304 | 0 ulp |
| e^{709} | 8.218407461554972e+307 | 8.218407461554662e+307 | 311 ulp | 8.218407461554972e+307 | 0 ulp |
| e^{-70} | 3.975449735908647e-31 | 3.975449735908662e-31 | 17 ulp | 3.975449735908647e-31 | 0 ulp |
| e^{e} | 15.154262241479264 | 15.154262241479259 | 3 ulp | 15.154262241479262 | 1 ulp |
| e^{e^{2}} | 1618.1779919126534 | 1618.1779919126518 | 7 ulp | 1618.1779919126539 | 2 ulp |
| e² | 7.38905609893065 | 7.3890560989306495 | 1 ulp | 7.38905609893065 | 0 ulp |
| e³ | 20.085536923187668 | 20.085536923187664 | 1 ulp | 20.085536923187668 | 0 ulp |
| ³√e | 1.3956124250860895 | 1.39561242508609 | 2 ulp | 1.3956124250860895 | 0 ulp |
| (e)⌄(1/70) | 2.515438670919167e+30 | 2.5154386709191576e+30 | 33 ulp | 2.515438670919167e+30 | 0 ulp |
| e^{710} | 2.2339947661617110312536...e+308 | 2.2339947661615736968949...e+308 | rel -6.15e-14 | 2.2339947661617110312536...e+308 | rel -9.83e-65 |
| e^{1000} | 1.9700711140170469938888...e+434 | 1.9700711140168764168358...e+434 | rel -8.66e-14 | 1.9700711140170469938888...e+434 | rel -1.34e-64 |
| e^{-720} | 2.0322308024242931528666...e-313 | 2.0322308024244198434191...e-313 | rel 6.23e-14 | 2.0322308024242931528666...e-313 | rel 9.68e-65 |
| e^{-1000} | 5.0759588975494567652918...e-435 | 5.0759588975498962631881...e-435 | rel 8.66e-14 | 5.0759588975494567652918...e-435 | rel 1.34e-64 |
| e^{10^{6}} | 3.0332153968020875450864...e+434294 | 3.0332153965394589830849...e+434294 | rel -8.66e-11 | 3.0332153968020875450864...e+434294 | rel -1.34e-61 |
| e^{-10^{6}} | 3.2968314780885585789689...e-434295 | 3.2968314783740121314068...e-434295 | rel 8.66e-11 | 3.2968314780885585789689...e-434295 | rel 1.34e-61 |
| (e)⌄(1/1000) | as e^{1000} | as e^{1000} | rel -8.66e-14 | as exp(1000) | rel -1.34e-64 |
| (e)⌄(2^{70}) | 1.0000000000000000000008470329472543003390686812... | 1.0000000000000000000008470329472543002657290017... | rel -7.33e-38 | 1.0000000000000000000008470329472543003390686812... | rel -1.00e-72 |
| e^{1000+i} | 1.0644339656276252802739...e+434+1.6577576804535142975932...e+434i | 1.0644339656275332606345...e+434+1.6577576804533706697892...e+434i | rel 8.64e-14, 8.66e-14 | 1.0644339656276252802739...e+434+1.6577576804535142975932...e+434i | rel 1.71e-48, 1.71e-48 |

Already 0 ulp today, and 0 ulp through exp: `e⁻¹`, `√e`, `√(e)`, `e^{1/2}`, `e^{1/3}`, `e^{0.1}`, `(e)⌄(2)`, `(e)⌄(3)`, `(e)⌄(7)`, `(e)⌄(-2)`, `e⌄-2`, `(e)⌄(10^{6})`, `e^{i}` (0 ulp per part).

The same today and through exp: `e^{iπ}` and `exp(iπ)` are both `(-1+1.2246467991473532e-16j)`, the residue of the complex exp on the double π; `e^{0}`, `e^{1}`, `e^{}` (`1.0`, `2.718281828459045`, `1.0`); `(e)⌄(0)` and `exp(1/0)` are both `Math Error: Math error`; `(e)⌄(i)` and `exp(1/i)` are both `(0.5403023058681398-0.8414709848078965j)`; `e^{10^{400}}` and `exp(10^{400})` are both `inf`.

The exp kernel is correctly rounded on the double it gets; the ulps left above come from the exponent, which is a rounded double before exp sees it. `scripts/native_probe apply exp dbl:X | scripts/probe grade - --expected "exp(arb(X))"` gives 0 ulp at X = `7.38905609893065` (the double of `exp(2)`), `2.718281828459045` (the double of `e`), `70`, `709`, `-70` and `0.1`. So `e^{e}` keeps 1 ulp and `e^{e^{2}}` 2 ulp through exp, from the exponent, and `exp(2ln(3))` is `9.000000000000002` where the exact value is `9`: `exp(2.1972245773362196)` is `9.000000000000002`, 0 ulp; today's `e^{2ln(3)}` = `9.0` is the double e's error cancelling the exponent's. Likewise `e^{ln(2)+ln(3)}` is `5.999999999999999` today and `6.0` through exp (`exp(1.791759469228055)` = `6.0`, 0 ulp).

An error through exp names exp: `e^{[1, 2]}` is `Math Error: unsupported operand type for pow` today, `(e)⌄([1, 2])` is `Math Error: unsupported operand type for root` today; `exp([1, 2])` is `Invalid expression: exp is not defined for a list or point` (a call's own check, which a power or root does not pass through).

Since #309 (2026-12-04) `scripts/probe eval --ref` is gone: the reference is `scripts/probe ref "EXPR" --digits 80` on the python-flint form (`exp(acb(1000, 1))`, `exp(fmpq(1, 2**70))`), and a TCalc row is graded with `scripts/probe eval FORM --only eval --unit RAD | scripts/probe grade - --expected "EXPR" --unit RAD`.

## 2026-12-02, master e0c7c67: the cost of exp against pow, sqr and root

Median ns of 20001 runs, `scripts/native_probe apply OP OPERANDS --time 20001`, one run each; the base is `dbl:0x1.5bf0a8b145769p+1`.

- `^` base `int:70`: 2198; `exp int:70`: 1515.
- `^` base `int:1000` (2001 runs): 13993; `exp int:1000`: 11098.
- `⌄` base `int:3`: 2349; `exp rat:1/3`: 1429.
- `²` base: 1369; `exp int:2`: 1549.

The whole row, tokenize included, `scripts/native_probe eval FORM --unit RAD --time 20001`: `e^{70}` 8182, `exp(70)` 4662, `e²` 3797, `exp(2)` 4709 (a second run: 8148, 4626, 3713, 4618); `e^{1000}` 19834, `exp(1000)` 14549, `(e)⌄(3)` 7794 (measured on the LaTeX form), `2^{70}` 26630 (one run).

## 2026-12-02, master e0c7c67: more forms, from the bug issues' patterns

The patterns of the type:Bug issues labelled `area: scientific` or `native: calc` (#239, #240, #245, #249, #271, #274, #278, #288), turned into powers of `e`, `scripts/probe eval - --unit RAD --ref` (inputs on stdin, since a leading `-` reads as an option):

| Input | Expected | Today | Through exp |
|---|---|---|---|
| e^{709.5} | 1.3549863193146328e+308 | BigReal, rel -6.14e-14 | float 1.3549863193146328e+308, 0 ulp |
| e^{-708} | 3.307553003638408e-308 | 3.3075530036385323e-308, 252 ulp | 3.307553003638408e-308, 0 ulp |
| e^{-709} | 1.2167807506234230655164e-308 | BigReal, rel 6.14e-14 | BigReal, rel 9.52e-65 |
| e^{-744} | 7.6719447041799790739497e-324 | BigReal, rel 6.44e-14 | BigReal, rel 1.00e-64 |
| e^{-745.5} | 1.7118422504935768395940e-324 | BigReal, rel 6.45e-14 | BigReal, rel 6.41e-56 |
| e^{-746} | 1.0382848095158282394250e-324 | BigReal, rel 6.46e-14 | BigReal, rel 1.03e-64 |
| e^{-747} | 3.8196363550148033159244e-325 | BigReal, rel 6.47e-14 | BigReal, rel 9.88e-65 |
| e^{10^{7}} | 6.59223253461843948956e+4342944 | BigReal, rel -8.66e-10 | BigReal, rel -1.34e-60 |
| e^{710+i} | 1.2070325234545280579010e+308+1.8798417759377814520546e+308i | BigComplex, rel 6.13e-14, 6.15e-14 | BigComplex, rel 1.11e-48, 1.11e-48 |
| e^{-1000+i} | 2.7425522968378718646423e-435+4.2712721323653460341974e-435i | BigComplex, rel 8.67e-14, 8.65e-14 | BigComplex, rel 1.71e-48, 1.71e-48 |
| e^{1e-400i} | 1+1e-400i | 1+9.99999999999999913415788971e-401i, rel 0, 8.66e-17 | 1+1.00000000000000000000000000000000000000000000000000146e-400i, rel 0, 1.46e-51 |
| e^{9007199254740993i} | 0.42879043184470447664087...-0.90340398801335377162...i | -0.33040042180785318958...-0.94384085590166772058...i, rel 1.77, 0.0448 | 0.42879043184470447664087...-0.90340398801335377162...i, rel 8.76e-51, 5.27e-51 |
| e^{3^{40}/3^{39}} | 20.085536923187667740928529654581717896987907838554 | BigReal 20.085536923187662523657426895773681168823516125, rel -2.60e-16 | BigReal, rel 1.26e-66 |
| e^{1000}/e^{999} | 2.7182818284590452353602874713526624977572470936999 | BigReal 2.718281828459044999999999999999999999999999999999 (the double e) | BigReal, rel -1.82e-66 |
| -e^{2} | -7.38905609893065 | -7.3890560989306495, 1 ulp | -7.38905609893065, 0 ulp |
| (e)⌄((-9223372036854775807-1)) | 0.99999999999999999989157978275144955660513219166711726639705314543129356808549523 | float 1.0 | float 1.0: the exponent is Recip's `float -1.0842021724855044e-19` (`(-9223372036854775807-1)⁻¹`), and exp of it rounds to 1.0; `exp(1/(-9223372036854775807-1))`, a Div, is a BigReal within rel -5.76e-78; `exp_of_root` takes the reciprocal with Div since 2026-12-05, so this row becomes that BigReal |

`e^{1e-400i}` and `e^{9007199254740993i}` today raise the double `e` to a BigComplex exponent: `log` of the lifted `e` is $1 - 8.66 \times 10^{-17}$, and at an imaginary part of $2^{53}+1$ that error turns the angle by about 0.78 radians (the phase of today's value against the reference).

The same through either path: `e^{709+i}` (1 ulp, 0 ulp per part, both), `e^{iπ/2}` (`(6.123233995736766e-17+1j)`, both), `e^{ln(3^{40})}` (`12157665459056928801`, the identity), `e^{10^{20}}` (`inf`), `e^{-10^{20}}` (`0`). `(-e)^{2}` is `7.3890560989306495`, 1 ulp, and is not a power of `e` to the rule: its base row is `(-e)`.

Not graded: `e^{9007199254740993}` is `1.565035530790902671…e+3911776933737095` today and `1.255821284068038965…e+3911776933737095` through exp; `--ref-digits 100` on the exp row did not finish in 110 s (two attempts, the first at 200 digits stopped by hand).

## 2026-12-02, master e0c7c67: exp loses an exact exponent a double does not hold (#298)

Exp has no Rational arm, so `coerce` casts an exact exponent to a double first, and exp multiplies the cast's error by the exponent. `709.78` is `Rational 35489/50` (`scripts/native_probe literal 709.78`). The kernel is 0 ulp on the double it gets (`scripts/native_probe apply exp dbl:709.78 | scripts/probe grade -`); the loss is the cast. The BigReal arm is right (the exponent forced there with `x*10^{400}/10^{400}`):

| Input | Expected | Today | e^{x} today | Through BigReal |
|---|---|---|---|---|
| exp(709.78) | 1.7928227943945646e+308 | 1.7928227943945155e+308, 246 ulp | BigReal, rel -6.15e-14 | 1.79282279439456453779339412645104312061923741191240237133…e+308 |
| exp(-700.3) | 7.304228033645383e-305 | 7.304228033645715e-305, 328 ulp | 7.304228033645987e-305, 597 ulp | 7.30422803364538320719386989007661850909431393027184403952…e-305 |
| exp(500/3) | 2.412201874107347e+72 | 2.412201874107324e+72, 58 ulp | 2.4122018741073025e+72, 113 ulp | 2.4122018741073467624779823187240577715657075943814025346…e+72 |
| exp(100.1) | 2.970828889515824e+43 | 2.9708288895158073e+43, 34 ulp | 2.9708288895157915e+43, 66 ulp | 2.97082888951582427772855043769927913050027115775661326…e+43 |
| exp(1000/3) | 5.818717881446996e+144 | 5.818717881446886e+144, 159 ulp | not measured | not measured |
| exp(30.7) | 21519917121859.312 | 21519917121859.297, 4 ulp | 21519917121859.26, 13 ulp | not measured |

Below the size where the cast's error shows, exp is right: `exp(22/7)`, `exp(2.5)`, `exp(-0.3)`, `exp(0.1)`, `exp(1/3)` are 0 ulp.

## 2026-12-03, master fa1e7d5: flat op forms, Cbrt, wrapped-paren log bases and closed-form sums (#241)

Re-measured in flat op form (`scripts/probe eval ... --unit RAD --ref`):

| Input | Expected | Today | Error | Through exp / identity |
|---|---|---|---|---|
| ³√e | 1.3956124250860895 | 1.39561242508609 | 2 ulp | 1.3956124250860895 (0 ulp, `exp(1/3)`) |
| ³√(e) | 1.3956124250860895 | 1.39561242508609 | 2 ulp | 1.3956124250860895 (0 ulp) |
| cbrt(e) | 1.3956124250860895 | 1.39561242508609 | 2 ulp | 1.3956124250860895 (0 ulp) |
| (e)⌄(1/70) | 2.515438670919167e+30 | 2.5154386709191576e+30 | 33 ulp | 2.515438670919167e+30 (0 ulp) |
| (e)⌄(1/1000) | as e^{1000} | as e^{1000} | rel -8.66e-14 | as exp(1000) (rel -1.34e-64) |
| (e)⌄(2^{70}) | 1.0000000000000000000008470329472543003390686812... | 1.0000000000000000000008470329472543002657290017... | rel -7.33e-38 | rel -1.00e-72 |
| e⌄e⌄2 | 1.8340573791984875 | 1.8340573791984873 | 1 ulp | inner `e⌄2` -> `exp(1/2)`, outer `e⌄(exp(1/2))` |
| (e)² | 7.38905609893065 | 7.3890560989306495 | 1 ulp | 7.38905609893065 (0 ulp, `exp(2)`) |
| ((e))³ | 20.085536923187668 | 20.085536923187664 | 1 ulp | 20.085536923187668 (0 ulp, `exp(3)`) |
| cbrt((e)) | 1.3956124250860895 | 1.39561242508609 | 2 ulp | 1.3956124250860895 (0 ulp, `exp(1/3)`) |
| (e)^{ln(5)} | 5 | 4.999999999999999 | 1 ulp | exact `int 5` once `log_of_base` unwraps parens |
| (10)^{log(5)} | 5 | 5.000000000000001 | 1 ulp | exact `int 5` once `log_of_base` unwraps parens |
| (e)^{log_{e}(5)} | 5 | 4.999999999999999 | 1 ulp | exact `int 5` once `same_row` unwraps parens |
| (10)^{log_{10}(5)} | 5 | 5.000000000000001 | 1 ulp | exact `int 5` once `same_row` unwraps parens |
| log_{(e)}(e^{5}) | 5 | 5.0 (float) | wrong type | exact `int 5` once `same_row` unwraps parens |
| log_{e}((e)^{5}) | 5 | 5.0 (float) | wrong type | exact `int 5` once `same_row` unwraps parens |
| log_{10}((10)^{5}) | 5 | 5/1 (Rational) | wrong type | exact `int 5` once `same_row` unwraps parens |
| log_{(2)}(2^{62}) | 62 | 61.999999999999999999999999999999999999999999999999999999999999999999999992 (BigReal; `62` BigReal since #303, 2026-12-05) | lost exactness | exact `int 62` once `same_row` unwraps parens |
| log_{2}((2)^{62}) | 62 | 61.999999999999999999999999999999999999999999999999999999999999999999999992 (BigReal; `62` BigReal since #303, 2026-12-05) | lost exactness | exact `int 62` once `same_row` unwraps parens |

- `³√x` (`OpId::Cbrt`, `call_arity = 1`) is a keypad key (`keypad_defins.py`, shifted `SQRT`) and was missing from the earlier sweep; it loses 2 ulp today while `exp(1/3)` is 0 ulp.
- Flat `(e)⌄([1, 2])` gives `Math Error: unsupported operand type for root` today; routing `Root` through `apply(Recip, degree)` before `apply(Exp, ...)` would report `unsupported operand type for recip` unless `Collection` is handed straight to `apply(Exp, ...)`. Recip is replaced by Div since 2026-12-05: `(0i)⁻¹` is `BigComplex inf` while `1÷(0i)` and `(e)⌄(0i)` are `Math Error: Math error`, so Recip would turn that error into `inf` (`scripts/probe eval "(e)⌄(0i)" "(0i)⁻¹" "1÷(0i)" --only eval`).
- Flat `Root` RPN guards (`scripts/probe layers`): `e⌄e` (`rpn: e e ⌄`, `1.444667861009766`, 0 ulp, identical to `exp(1/e)`), `e!⌄3` (`rpn: e ! 3 ⌄`, `1.6211794079207502`), `e²⌄3` (`rpn: e ² 3 ⌄`, `1.9477340410546757`), `e + 2⌄3` (`rpn: e 2 3 ⌄ +`, `3.978202878353918`).
- `exp` BigReal guard-digit difference between Boost 1.83 (CI `ubuntu-24.04`, measured 2026-12-02 above) and local Boost 1.90 (measured 2026-12-03 on `f4fbc2d`): `exp(10^{7})` is rel `-1.42e-66` on Boost 1.90 vs `-1.34e-60` on Boost 1.83; `exp(10^{6})` is `-1.42e-67` vs `-1.34e-61`; `exp(1000)` is `-1.42e-70` vs `-1.34e-64`; `exp(-745.5)` is `6.41e-56` on both; `BigComplex` rows (`exp(1000+i)` `1.71e-48`, `exp(1e-400i)` `0, 1.46e-51`, `exp(9007199254740993i)` `8.76e-51, 5.27e-51`) match on both. Since c1ecc2d the CMake floor and CI are Boost 1.90, so the test bounds are calibrated on Boost 1.90 alone.
- `closed_forms.cpp` handles a geometric sum of `e^{n}` (`n = 1..100`) without `exact.cpp`, returning `4.252538703689254e+43` against `4.252538703689276e+43` (~35 ulp off); separate path, out of scope for #241.

## 2026-12-05, fix/e-power-exp 4329130: a root of e through exp is slower than the old root (Debug)

- The spec's Cost section expected `(e)⌄(3)` to be faster through exp. It is slower: `exp_of_root` runs two `apply` calls, and the Div is the larger one.
- `scripts/native_probe eval --unit RAD --time 20001`, base `3f905c8` against `4329130`, two runs each: `(e)⌄(3)` 9008 and 8816 against 13332 and 13239 ns; `e⌄3` 6026 and 6013 against 10131 and 10353 ns.
- `scripts/native_probe apply --unit RAD --time 20001`: `÷ int:1 int:3` 3930 ns (Rational `1/3`), `exp rat:1/3` 1389 ns, `⌄ dbl:e int:3` 2388 ns. Div plus Exp is about 5.3 µs where the old root alone was 2.4 µs.
- `e^{70}` (7921 against 5814 ns) and `e^{1000}` (20401 against 15584 ns) are faster, as the spec expected. `2²` and a paren-heavy row without e (`(1+2)*(3+4)+(5-6)*(7+8)+(9+10)*(11-12)`) moved by 1 to 3 percent, not repeated across reruns here.

## 2026-12-05, fix/e-power-exp 4329130: e against the numbers of the Pow, exp and root bug issues

- 61 cases: the inputs of #298, #263, #264, #303, #314, #255, #239, #240, #245, #249, #271, #274 and #288 used as an exponent or degree of e, plus the edges of double's range. Base `3f905c8` against HEAD in one call, `scripts/probe eval --unit RAD --only eval --vs <base worktree>/src - < cases`, and the references with `scripts/probe ref --digits 30 --unit RAD - < refs`.
- 24 same, 37 changed. Right on HEAD where the base was wrong: `e^{2^{53}}`, `e^{-745.2}` and `e^{-745.1332191019411}` (BigReal, every digit), `e^{0.1234567890123456789012}`, `e^{7^{30}/7^{29}}`, `e^{10^{60}/10^{59}}`, `(e)⌄(3^{39}/3^{40})`, `(e)⌄(10^{23})`.
- An exponent a double does not hold still loses digits, now through #298's cast instead of the double e: HEAD is exp of the exponent's double. `e^{709.78}` 246 ulp, `e^{1000/3}` 159 ulp (both the #298 table's values); `e^{41/3}` 4 ulp (base 10), `(e)⌄(3/41)` 4 ulp (base 3, one ulp worse), `e^{-708.3964185322641}` `2.2250738585072626e-308` against `2.225073858507215e-308`. `e^{709.782712893384}` is past double's range (`1.79769313486232158e+308`) and HEAD gives the finite float `1.7976931348622732e+308` (base: BigReal `1.79769313486221e+308`, also wrong).
- `e^{9007199254740993}`: the exponent is cast to `2^{53}`, so HEAD is `e^{2^{53}}`, `1.2558e+3911776933737095`, against `3.4137e+3911776933737095` (base `1.5650e+...`, also wrong). Same for `e^{-9007199254740993}`.
- `e^{(0i)⁻¹}`: base `Math error`, HEAD `BigComplex inf`, because `(0i)⁻¹` is `inf` (#314) and exp takes it where the old pow rejected it.

## 2026-12-05, fix/e-power-exp 4329130: a wider sweep of e as a base, in forms no issue lists

- 93 value cases (integer, decimal and fraction exponents from `1e-300` to `10!`, the subnormal band `-740` to `-1000.5`, constants and nested powers, complex exponents up to `1e15i`, roots of degree `2` to `1e300` and complex, `(e²)³`, `e⁻¹⁻¹`, `2e^{3}`, `e^{2}e^{3}`, `ln(e^{1000})`) and 14 structural ones (collections, `!`, `gcd`, `mean`, sums and products, `log_{e}`, DEG). HEAD equals `exp(...)` typed directly on every value row; the only rows off the reference are #298's cast (`e^{2/3}` 1 ulp), the complex exp kernel's 1 ulp (`e^{-1-i}`, `e^{500+500i}`; the base's `exp(-1-i)` is the same) and a double intermediate (`e^{e^{e}}` 14 ulp, 50 on the base).
- The closed geometric sum still reads e as a double (#315, since d9f54a8; not a regression, the base's term-by-term sum was wrong too): `\sum_{n=1}^{5} e^{n}` is 2 ulp off and `\sum_{n=1}^{100} e^{n}` 45 ulp, on the base and on HEAD; `--no-closed-forms` is right on HEAD. `geometric_sum_real` in `closed_forms.cpp` resolves the ratio to a double and calls `std::pow`.
- `scripts/probe eval '\sum_{n=1}^{5} n'` loses the input on its editor layer (`probe editor` shows an empty slot, where `\frac{1}{2}` builds a Fraction), so sums are probed with `scripts/native_probe eval`.

## 2026-12-05, fix/e-power-exp 3c96e19: timings after the fix (Debug)

`scripts/native_probe eval --unit RAD --time 20001 'e^{70}' 'e^{1000}' 'e²' '³√e' '(e)⌄(3)' '√(e)' '2^{70}' '2²' '³√2' '√2' '(2)⌄(3)'`, one run on each build in the same session, median ns of 20001 runs. Base is a Debug build of `3f905c8` in a scratch worktree.

| Row | 3f905c8 | 3c96e19 |
|---|---|---|
| e^{70} | 8091 | 6133 |
| e^{1000} | 21027 | 16539 |
| e² | 3780 | 3993 |
| ³√e | 3759 | 3808 |
| (e)⌄(3) | 9238 | 13695 |
| √(e) | 4282 | 4135 |
| 2^{70} | 20883 | 20861 |
| 2² | 4401 | 4538 |
| ³√2 | 11566 | 11882 |
| √2 | 11938 | 12196 |
| (2)⌄(3) | 16628 | 17250 |

A power of e is faster through exp. A root of e is slower: Div plus Exp against one root (the entry above). The rows without e move by 0 to 4 percent, inside the run-to-run spread the whole-branch review measured.
