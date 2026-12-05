# A power of e through exp

Issue #241. Milestone: First release (22). Measurements: [e-power.md](../findings/e-power.md), taken on 2026-12-02 on master e0c7c67 and re-measured in flat op form on 2026-12-03 on master fa1e7d5 with `scripts/probe eval --ref` (replaced by `scripts/probe ref` and `probe grade --expected` since #309), `layers`, `editor` and `scripts/native_probe apply`, `kernel --arms`, `eval --time` (`--unit RAD`; no case here reads the angle unit).

## The bug

The constant `e` is a double, `0x1.5bf0a8b145769p+1`, below $e$ by about $1.45 \times 10^{-16}$, relative $5.32 \times 10^{-17}$ ($8.66 \times 10^{-17}$ on the BigReal arm, which lifts it from its shortest decimal `2.718281828459045`). Every op that takes `e` as its base gets that double, and a power multiplies the relative error by its exponent: `e^{70}` is 33 ulp off, `e^{709}` 311 ulp, and past double's range the BigReal arm is lifted from the same double, so `e^{1000}` keeps 13 digits of the 50 BigReal holds (rel `-8.66e-14`) and `e^{10^{6}}` 10 (rel `-8.66e-11`). The root of `e` loses the same way at a small degree (`(e)⌄(1/70)` 33 ulp, `(e)⌄(2^{70})` rel `-7.33e-38`), `³√e` / `cbrt(e)` is 2 ulp off, and `e²`, `e³` are 1 ulp off.

The exp kernel has none of it: it is correctly rounded on the double it gets (0 ulp on every probed operand), and its BigReal arm is within rel `1.34e-61` at worst on the rows below.

## Decisions (human agent, 2026-12-02 and 2026-12-03)

- Every power and root of `e` runs as exp: `e^{x}`, `(e)⌄(n)` (both the flat binary op and the keypad root widget), `e²`, `e³`, `e⁻¹`, `√e` / `sqrt(e)` and `³√e` / `cbrt(e)`. The forms that are 0 ulp today go through exp too: one route for every power or root of `e`, not a choice per op.
- An error from such a power or root names exp: both `e^{[1, 2]}` and `(e)⌄([1, 2])` say `unsupported operand type for exp`. The user manual says so in a sentence or two.
- All op, eval and precision tests for this spec use flat op forms (`(e)⌄(n)`, `√(e)`, `³√e`, `e²`, `e³`, `e⁻¹`), with `e^{x}` only for `Pow` in e2e expressions (per `docs/rules/ai/tests.md`).
- `e^{iπ}` is not in this spec: `exp(iπ)` gives the same `(-1+1.2246467991473532e-16j)`, the complex exp on the double π, which is its own issue.

## Approaches

- A. Each op whose base can be `e` gets an exact rule that hands the exponent to exp, and `walk_rpn` tracks structurally-`e` operand slots so flat binary `OpId::Root` (`(e)⌄(n)`) reaches the same `exp_of_root` helper before `e` becomes a double. Chosen; below.
- B. Only the forms with a seen loss when this was first measured (`e^{x}`, `e²`, `e³`). Rejected: it is the same rule with fewer rows, and both `(e)⌄(1/70)` (33 ulp) and `³√e` (2 ulp) lose the same way.
- C. Lift `e` to BigReal wherever it is read. Rejected: every expression with `e` in it would run in BigReal, and a power on the lifted `e` is a Boost pow on a 50-digit base, not exp.
- D. Catch it in `apply`. Rejected: by then `e` is a double, and `2.718281828459045` typed by hand is the same double; a token in `apply` was ruled out before.

## How it runs today

- `e^{x}` and `(e)^{x}` are a Pow latex token (the tokenizer's `fold_script` has no flat form for `^`). `eval_latex` tries Pow's latex rule, `pow_of_log` (`exact.cpp`), which answers only `e^{ln u}`, `10^{log u}` and `b^{log_{b} u}` (currently without `unwrap_paren` on the base, so `(e)^{ln(5)}` and `(10)^{log(5)}` decline and are 1 ulp off); otherwise `latex_operands` evaluates both sides (an empty side is `0`) and `apply` runs Pow on `e` as a double.
- `(e)⌄(n)` is a binary `OpToken(OpId::Root)` evaluated in `walk_rpn` through `eval_op`; the keypad `ROOT` key produces a Root latex token evaluated in `eval_latex` (empty degree defaults to `2` in `latex_operands`). Root has no exact rule on either path.
- `e²`, `e³`, `e⁻¹` are Sqr, Cube and Recip after the `e` token; `√e`, `√(e)` and `sqrt(e)` are Sqrt (`OpId::Sqrt`); `³√e`, `³√(e)` and `cbrt(e)` are Cbrt (`OpId::Cbrt`). `walk_rpn` asks the token rule of the op that follows an operand token (`exact::token_rule(next_id)`), and `eval_call` asks it for a one-argument call; Sqr, Cube, Recip, Sqrt and Cbrt have no row in `kExactRows`.
- Exp is `unary(OpId::Exp, TCALC_CALL(exp))` with the double, complex, BigReal and BigComplex arms and no Rational arm; a double result that overflows or underflows is run again in BigReal by `promote_range` (`exp(-720)` is a BigReal within rel `9.68e-65`).

## The design

The rules live in `src/native/lib/eval/exact.cpp` (with `is_euler_e` and `exp_of_root` declared in `src/native/lib/eval/internal/exact.hpp`), and `walk_rpn` in `src/native/lib/eval/eval.cpp` routes flat binary `OpId::Root` on `e` to the same helper.

- One predicate (`exact::is_euler_e(std::span<const Token> row)`): whether a row is the constant `e`, through wrapping parens (`unwrap_paren`, which peels a paren of any kind). `log_of_base` calls `unwrap_paren(row)` once at entry and reuses `is_euler_e` for its `e` check, and `same_row` unwraps both sides with `unwrap_paren` and requires `!a.empty()`, so a paren of other than one element (which `unwrap_paren` returns empty) matches no base and keeps its own error (`(x,2)^{log_{(3,4)}(5)}`: undefined variable x; `()^{log_{(1,2)}(5)}`: empty Point). `log_subscript` unwraps its row as `log_argument` does, or `(10)^{(log_{2}(5))}` reads `log_{2}` as the implicit base ten and gives `5`, and `log_of_power` declines an empty exponent, which `eval_row` cannot evaluate (`log_{(2)}(2^{})` is `0`). That makes both implicit-base (`(e)^{ln(5)}`, `(10)^{log(5)}`) and explicit-base (`(e)^{log_{e}(5)}`, `(10)^{log_{10}(5)}`, `log_{(e)}(e^{5})`, `log_{e}((e)^{5})`, `log_{(2)}(2^{62})`) identities cancel symmetrically to their exact operand, and keeps the test of what `e` is in one place.
- One way to the value: `apply(c, OpId::Exp, args_of(std::move(exponent)), unit)`, where `args_of`, moved from `eval.cpp`'s anonymous namespace into a new `src/native/lib/eval/internal/helpers.hpp` so `exact.cpp` reaches it (`code.md`: a layer's helpers go in its `internal/helpers.hpp`), moves its operands into a `std::vector<Value>` (avoiding braced-init `std::initializer_list<Value>` copies). Arm choice, the double retry, range promotion and every error stay in `apply`; the rules restate none of them.
- Pow, latex phase: `pow_of_log` first, as today, so `e^{ln u}` keeps its exact answer; then, when the base is `e`, exp of the exponent row's value. A row has one latex slot, so Pow's slot names a rule that tries the two in that order, each still its own function.
- One Root helper (`exact::exp_of_root(Value degree, const Calculator &c, Calculator::AngleUnit unit)`): takes `degree` by value so callers move into it without copying. If `degree` holds a `Collection`, calls `apply(c, OpId::Exp, args_of(std::move(degree)), unit)` so `(e)⌄([1, 2])` raises `Math Error: unsupported operand type for exp` (not `recip`); otherwise takes the reciprocal by `apply(c, OpId::Div, …, unit)` on `1` and the moved `degree` so `1/3` stays exact, a BigReal degree goes through `checked_div`, and a zero degree of any arm is Div's own error (`1÷0`, `1÷(0i)`, `(e)⌄(0)` and `(e)⌄(0i)` all give `Math Error: Math error` today). Recip would not do: `(0i)⁻¹` is `BigComplex inf`, so `(e)⌄(0i)` would turn its error into `inf`. Then it calls `apply(c, OpId::Exp, args_of(std::move(exponent)), unit)`.
- Root, latex phase (a new row in `kExactRows`): when the base is `e` and the degree row is non-empty, evaluates the degree row and calls `exp_of_root`.
- Root, flat binary path (`walk_rpn` in `eval.cpp`): keeps a local `std::vector<std::size_t> euler_slots` (empty and unallocated on every row that contains no `e` token). Pushing a single operand token (`TokenKind::Const`, or `TokenKind::Paren` after `eval_elements` when `has_open`) for which `exact::is_euler_e` is true records its stack index before pushing onto `stack`. After any non-intercepted `eval_op` pops operands and BEFORE `stack.push_back(std::move(result))`, `walk_rpn` trims `euler_slots` entries `>= stack.size()` so an op that replaces slot 0 (such as `e!⌄3`) cannot leave a stale `e` slot behind. Before `eval_op` runs for `OpId::Root`, if `stack.size() >= ops::kBinaryOperands`, `walk_rpn` trims entries `>= stack.size() - ops::kBinaryOperands` while checking whether `stack.size() - ops::kBinaryOperands` was present; when present, it pops `degree` and the discarded `e` base and pushes `exact::exp_of_root(std::move(degree), c, unit)`. This handles `(e)⌄(1/70)`, `e⌄3`, `e⌄-2`, `e⌄e⌄2`, `2*e⌄3`, `(e)⌄([1, 2])`, `e!⌄3` and `e + 2⌄3` with zero heap allocation on non-`e` expressions.
- Sqr, Cube, Recip, Sqrt and Cbrt, token phase (new rows): when the operand row is `e`, exp of the op's own exponent. One templated rule `template <int Num, int Den = 1>` takes the exact rational exponent `Value{Rational(Num, Den)}` as a template argument in each op's row, as `fold_rule<…, 0>` and `fold_rule<…, 1>` carry the identity of gcd and lcm; the shared rule does not branch on the op. The rows pass `<kSquare>`, `<kCube>`, `<kReciprocal>`, `<1, kSquare>` and `<1, kCube>` (all existing `int` constants; `coerce` downcasts to double today and stays ready for #298). Each of the five has a call arity of 1, which `token_rules_take_one_argument` asserts.
- An empty exponent or degree in a latex token declines, and the row runs as it does today: `e^{}` (the POW key writes it) is `1.0`, and an empty-degree root (`\root{e}{}`, written by the ROOT key) evaluates `√e`, `1.6487212707001282`, 0 ulp. Without the check the rule would evaluate an empty row, which is a Malformed error, where `latex_operands` reads an empty side as `0` or `2`.

What does not change: `e^{ln u}` and its family (the identity runs first, and wrapped bases `(e)^{ln u}` and `(10)^{log u}` now match consistently too); a base that is not exactly `e` (`2e^{3}` is `2` times the Pow; `e^{2}²` squares the exp of `2`).

## Cases

Expected is python-flint at 80 digits, rounded to double for a double (`scripts/probe ref "EXPR" --digits 80`). Through exp is the same exponent through `exp(…)` today, which the rule makes the row's value. A BigReal or BigComplex row is shown to 23 digits; the test reads it at 80.

Red before the fix:

| Input | Expected | Today | Through exp / identity |
|---|---|---|---|
| e^{10} | 22026.465794806718 | 22026.465794806703 (4 ulp) | 22026.465794806718 (0 ulp) |
| e^{70} | 2.515438670919167e+30 | 2.5154386709191576e+30 (33 ulp) | 2.515438670919167e+30 (0 ulp) |
| e^{100} | 2.6881171418161356e+43 | 2.6881171418161212e+43 (29 ulp) | 2.6881171418161356e+43 (0 ulp) |
| e^{700} | 1.0142320547350045e+304 | 1.0142320547349667e+304 (310 ulp) | 1.0142320547350045e+304 (0 ulp) |
| e^{709} | 8.218407461554972e+307 | 8.218407461554662e+307 (311 ulp) | 8.218407461554972e+307 (0 ulp) |
| e^{-70} | 3.975449735908647e-31 | 3.975449735908662e-31 (17 ulp) | 3.975449735908647e-31 (0 ulp) |
| e^{e} | 15.154262241479264 | 15.154262241479259 (3 ulp) | 15.154262241479262 (1 ulp) |
| e² | 7.38905609893065 | 7.3890560989306495 (1 ulp) | 7.38905609893065 (0 ulp) |
| (e)² | 7.38905609893065 | 7.3890560989306495 (1 ulp) | 7.38905609893065 (0 ulp) |
| e³ | 20.085536923187668 | 20.085536923187664 (1 ulp) | 20.085536923187668 (0 ulp) |
| ((e))³ | 20.085536923187668 | 20.085536923187664 (1 ulp) | 20.085536923187668 (0 ulp) |
| ³√e | 1.3956124250860895 | 1.39561242508609 (2 ulp) | 1.3956124250860895 (0 ulp) |
| cbrt(e) | 1.3956124250860895 | 1.39561242508609 (2 ulp) | 1.3956124250860895 (0 ulp) |
| cbrt((e)) | 1.3956124250860895 | 1.39561242508609 (2 ulp) | 1.3956124250860895 (0 ulp) |
| (e)⌄(1/70) | 2.515438670919167e+30 | 2.5154386709191576e+30 (33 ulp) | 2.515438670919167e+30 (0 ulp) |
| e⌄e⌄2 | 1.8340573791984875 | 1.8340573791984873 (1 ulp) | 1.8340573791984875 (0 ulp) |
| (e)^{ln(5)} | 5 (int) | 4.999999999999999 (1 ulp) | 5 (int, identity) |
| (10)^{log(5)} | 5 (int) | 5.000000000000001 (1 ulp) | 5 (int, identity) |
| (e)^{log_{e}(5)} | 5 (int) | 4.999999999999999 (1 ulp) | 5 (int, identity) |
| (10)^{log_{10}(5)} | 5 (int) | 5.000000000000001 (1 ulp) | 5 (int, identity) |
| log_{(e)}(e^{5}) | 5 (int) | 5.0 (float) | 5 (int, identity) |
| log_{e}((e)^{5}) | 5 (int) | 5.0 (float) | 5 (int, identity) |
| log_{(2)}(2^{62}) | 62 (int) | 62 (BigReal; 61.99999999999999999999... before #303) | 62 (int, identity) |
| e^{710} | 2.2339947661617110312536e+308 | 2.2339947661615736968949e+308 (rel -6.15e-14) | 2.2339947661617110312536e+308 (rel -9.83e-65) |
| e^{1000} | 1.9700711140170469938888e+434 | 1.9700711140168764168358e+434 (rel -8.66e-14) | 1.9700711140170469938888e+434 (rel -1.34e-64) |
| e^{-720} | 2.0322308024242931528666e-313 | 2.0322308024244198434191e-313 (rel 6.23e-14) | 2.0322308024242931528666e-313 (rel 9.68e-65) |
| e^{-1000} | 5.0759588975494567652918e-435 | 5.0759588975498962631881e-435 (rel 8.66e-14) | 5.0759588975494567652918e-435 (rel 1.34e-64) |
| e^{10^{6}} | 3.0332153968020875450864e+434294 | 3.0332153965394589830849e+434294 (rel -8.66e-11) | 3.0332153968020875450864e+434294 (rel -1.34e-61) |
| e^{-10^{6}} | 3.2968314780885585789689e-434295 | 3.2968314783740121314068e-434295 (rel 8.66e-11) | 3.2968314780885585789689e-434295 (rel 1.34e-61) |
| (e)⌄(1/1000) | as e^{1000} | as e^{1000} (rel -8.66e-14) | as e^{1000} (rel -1.34e-64) |
| (e)⌄(2^{70}) | 1.0000000000000000000008470329472543003390686812 | 1.0000000000000000000008470329472543002657290017 (rel -7.33e-38) | 1.0000000000000000000008470329472543003390686812 (rel -1.00e-72) |
| e^{1000+i} | 1.0644339656276252802739e+434+1.6577576804535142975932e+434i | 1.0644339656275332606345e+434+1.6577576804533706697892e+434i (rel 8.64e-14, 8.66e-14) | 1.0644339656276252802739e+434+1.6577576804535142975932e+434i (rel 1.71e-48, 1.71e-48) |
| e^{709.5} | 1.3549863193146328e+308 | BigReal (rel -6.14e-14) | float 1.3549863193146328e+308 (0 ulp) |
| e^{-708} | 3.307553003638408e-308 | 3.3075530036385323e-308 (252 ulp) | 3.307553003638408e-308 (0 ulp) |
| e^{-709} | 1.2167807506234230655164e-308 | BigReal (rel 6.14e-14) | BigReal (rel 9.52e-65) |
| e^{-744} | 7.6719447041799790739497e-324 | BigReal (rel 6.44e-14) | BigReal (rel 1.00e-64) |
| e^{-745.5} | 1.7118422504935768395940e-324 | BigReal (rel 6.45e-14) | BigReal (rel 6.41e-56) |
| e^{-746} | 1.0382848095158282394250e-324 | BigReal (rel 6.46e-14) | BigReal (rel 1.03e-64) |
| e^{-747} | 3.8196363550148033159244e-325 | BigReal (rel 6.47e-14) | BigReal (rel 9.88e-65) |
| e^{10^{7}} | 6.5922325346184394895608e+4342944 | BigReal (rel -8.66e-10) | BigReal (rel -1.34e-60) |
| e^{710+i} | 1.2070325234545280579010e+308+1.8798417759377814520546e+308i | BigComplex (rel 6.13e-14, 6.15e-14) | BigComplex (rel 1.11e-48, 1.11e-48) |
| e^{-1000+i} | 2.7425522968378718646423e-435+4.2712721323653460341974e-435i | BigComplex (rel 8.67e-14, 8.65e-14) | BigComplex (rel 1.71e-48, 1.71e-48) |
| e^{1e-400i} | 1+1e-400i | 1+9.99999999999999913415788971e-401i (rel 0, 8.66e-17) | 1+1.00000000000000000000000000000000000000000000000000146e-400i (rel 0, 1.46e-51) |
| e^{9007199254740993i} | 0.42879043184470447664087-0.90340398801335377162036i | -0.33040042180785318958512-0.94384085590166772058417i (rel 1.77, 0.0448) | 0.42879043184470447664087-0.90340398801335377162036i (rel 8.76e-51, 5.27e-51) |
| e^{3^{40}/3^{39}} | 20.085536923187667740928529654581717896987907838554 | BigReal 20.085536923187662523657426895773681168823516125 (rel -2.60e-16) | BigReal (rel 1.26e-66) |
| e^{1000}/e^{999} | 2.7182818284590452353602874713526624977572470936999 | BigReal 2.718281828459045000000000000000000000000000000000000000000000000000000002 (the double e, rel -8.66e-17) | BigReal (rel -1.82e-66) |
| -e^{2} | -7.38905609893065 | -7.3890560989306495 (1 ulp) | -7.38905609893065 (0 ulp) |
| e^{[1, 2]} | Math Error: unsupported operand type for exp | Math Error: unsupported operand type for pow | (the error apply gives for exp) |
| (e)⌄([1, 2]) | Math Error: unsupported operand type for exp | Math Error: unsupported operand type for root | (the error apply gives for exp) |

These come from the patterns of the bug issues on the same ops (#239, #240, #245, #249, #271, #274, #278, #288): the edges of `power_needs_big` and of the subnormal band, an integer exponent past int64's double precision, an imaginary part past $2^{53}$ or below double's range, a BigReal exponent in its guard digits, a power divided by its neighbour, int64's minimum as a root degree.

One row changes type: `e^{709.5}` is a BigReal today, because `power_needs_big` reads the operands ($709.5 \cdot \log_{10} e > 308$), and a float through exp, which fits a double and is 0 ulp.

Another changes type through Div: `(e)⌄((-9223372036854775807-1))` is the float `1.0` today, the exp of Recip's double `-1.0842021724855044e-19`, and through exp of `1÷(-9223372036854775807-1)`, which is the exact BigReal `-1.08420217248550443400745280086994171142578125e-19`, the BigReal `0.99999999999999999989157978275144955660513219166711726639705314543129356808548947`, against python-flint's `0.99999999999999999989157978275144955660513219166711726639705314543129356808549523` (measured 2026-12-05).

`e^{e}` stays 1 ulp through exp: the exponent is the double `e`, and exp of that double is 0 ulp (`native_probe apply exp dbl:2.718281828459045 | probe grade - --expected "exp(arb(2.718281828459045))"`). The loss left is the exponent's, which is #275's multiprecision mode.

Two pinned rows of `test_log_inverse_exactness_the_golden_table_cannot_pin` (`tests/py/e2e/test_eval_e2e.py`) change value; both decline the identity and stay a float, as their ids say:

| Input | Today | Through exp | Exp on the exponent's double |
|---|---|---|---|
| e^{2ln(3)} | 9.0 | 9.000000000000002 | exp(2.1972245773362196) = 9.000000000000002, 0 ulp |
| e^{ln(2)+ln(3)} | 5.999999999999999 | 6.0 | exp(1.791759469228055) = 6.0, 0 ulp |

Today's `9.0` is the double `e`'s error cancelling the exponent's, not an exact answer.

Green before and after, the same value through exp (each 0 ulp, or the same error):

| Input | Value |
|---|---|
| e⁻¹ | 0.36787944117144233 |
| √e | 1.6487212707001282 |
| √(e) | 1.6487212707001282 |
| e^{1/2} | 1.6487212707001282 |
| e^{1/3} | 1.3956124250860895 |
| e^{0.1} | 1.1051709180756477 |
| (e)⌄(3) | 1.3956124250860895 |
| (e)⌄(-2) | 0.6065306597126334 |
| e⌄-2 | 0.6065306597126334 |
| (e)⌄(10^{6}) | 1.0000010000005 |
| e^{i} | 0.5403023058681398+0.8414709848078965i |
| (e)⌄(i) | 0.5403023058681398-0.8414709848078965i |
| e^{0} | 1.0 |
| e^{1} | 2.718281828459045 |
| e^{} | 1.0 |
| (e)⌄(0) | Math Error: Math error |
| (e)⌄(0i) | Math Error: Math error (Div's zero check; Recip of 0i is inf) |
| e^{ln 5} | 5 (int) |
| e^{ln(3^{40})} | 12157665459056928801 (BigReal, the identity) |
| e^{709+i} | 4.440424502042077e+307+6.915551420227227e+307i (1 ulp, 0 ulp against python-flint's 4.4404245020420765e+307+6.915551420227227e+307i) |
| e^{iπ/2} | 6.123233995736766e-17+1i (the separate issue) |
| e^{10^{20}} | inf (BigReal) |
| e^{-10^{20}} | 0 (BigReal) |
| (-e)^{2} | 7.3890560989306495 (1 ulp; its base row is (-e), not e, so the rule does not take it) |
| e⌄e | 1.444667861009766 (0 ulp; identical to exp(1/e)) |
| e!⌄3 | 1.6211794079207502 (slot 0 trimmed after Fact pops e) |
| e + 2⌄3 | 3.978202878353918 (slot 0 untouched by 2⌄3) |

## Exact exponents a double does not hold: #298

Exp has no Rational arm, so an exact exponent is cast to a double before exp runs, and exp multiplies the cast's error by the exponent: `exp(709.78)` is 246 ulp off, `exp(-700.3)` 328, `exp(1000/3)` 159, `exp(500/3)` 58, `exp(100.1)` 34 (findings). The kernel is 0 ulp on the double it gets, and its BigReal arm is right on these exponents. The cause is the one of #278 (a unary op whose Rational operand is not exactly a double), but #278's fix (`log1pl` from the exact parts, for a log near 1) does not reach exp, so it is its own issue, #298.

Through exp, `e^{709.78}`, `e^{-700.3}`, `e^{500/3}`, `e^{100.1}` and `e^{30.7}` reach exp with the same cast, so after this spec they carry #298's loss (34 to 328 ulp) instead of today's 66 to 597, or rel `-6.15e-14` on the BigReal arm (`e^{709.78}`). Their rows wait for #298.

## What the user sees

The rows above, and the error of a power or root of `e` naming exp. `docs/user-manual.md`, in "Scientific notation and the constant e", says in a sentence or two that a power or a root of `e` is computed as exp of its exponent, and that an error in one names exp (`e^{[1,2]}` and `(e)⌄([1,2])` report exp).

## Not in this spec

- `e^{iπ}` and `e^{iπ/2}` (above): a new issue, opened once the human agent approves it.
- An exact exponent a double does not hold, through exp: #298 (above).
- Geometric closed-form sum of `e^{n}` (`closed_forms.cpp`): evaluates `e` as a double without `exact.cpp` (`n = 1..100` is ~35 ulp off, findings); separate path.
- `e^{9007199254740993}`: `1.565035530790902671…e+3911776933737095` today and `1.255821284068038965…e+3911776933737095` through exp, not graded (python-flint did not finish, findings). No test row until a reference exists.
- The loss in the exponent itself (`e^{e}` 1 ulp, `e^{e^{2}}` 2 ulp through exp): #275.
- `e^70` as plain text is `e^{}` times `70`, `70.0`; typed key by key it is `e^{70}`.

## Tests

All op and eval tests below are written in flat op form (no `\root`, `\sqrt` or `\frac`; only `Pow` uses `e^{x}` in e2e expressions).

- The double rows, red first: rows of `ROOT_CASES` (`tests/py/e2e/test_eval_e2e.py`, `test_root_correctly_rounded`), which reads a float within a number of ulps; the golden table's `pytest.approx` would pass every row red today. `ulps` is 0, and 1 for `e^{e}`. Includes `³√e`, `cbrt(e)`, `(e)⌄(1/70)`, `e⌄e⌄2`, and `e^{709.5}` (red as a type today, a BigReal, and `test_root_correctly_rounded` asserts the float type first).
- The exponents of #298 (above): no row here; they are #298's.
- The BigReal and BigComplex rows (including `(e)⌄(1/1000)` and `(e)⌄(2^{70})`), red first: a new parametrized test beside `test_bigreal_close_results` using a `@dataclass(frozen=True)` row type (`docs/rules/ai/tests.md`), `Context(prec=100, Emax=MAX_EMAX, Emin=MIN_EMIN)` (needed because `e^{10^{7}}` has exponent `+4,342,944` past default `Emax=999999`), `abs(want)` on the RHS (for negative imaginary parts like `e^{9007199254740993i}`), python-flint's value at 80 digits, and the relative bound calibrated on Boost 1.90 (the CMake floor and CI since c1ecc2d), written with its date so the bound can only get tighter. It is a new test because `test_bigreal_close_results`'s bound, `1e-72`, is the exactness of an integer result, while these carry exp's own bound per row and a BigComplex row reads both parts.
- `e^{[1, 2]}` and `(e)⌄([1, 2])`, red first: rows of `test_collection_eval_errors` with `unsupported operand type for exp`.
- `(e)^{ln(5)}`, `(10)^{log(5)}`, `(e)^{log_{e}(5)}`, `(10)^{log_{10}(5)}`, `log_{(e)}(e^{5})`, `log_{e}((e)^{5})` and `log_{(2)}(2^{62})`, red first: exact `int` rows beside `test_log_inverse_exactness_the_golden_table_cannot_pin`.
- The green rows of the table above (`e^{1/3}`, `√e`, `√(e)`, `(e)⌄(3)`, `(e)⌄(-2)`, `e⌄-2`, `e⌄e`, etc.) go into the same tables as guards: the double ones into `ROOT_CASES`, `(e)⌄(0)` and `(e)⌄(0i)` beside the other Math Error rows, `e^{10^{20}}` (`"inf"`) beside `factorial-overflows-to-inf`, and `e^{-10^{20}}` (`"0"`) into `test_bigreal_exact_results` (not `test_native_eval_golden`, where `"0" in str(out)` would be vacuous).
- The two pinned rows take their new values, with the reason beside them (the exponent's double, findings).
- `exact_rule_cases` in `src/native/tests/unit/test_eval.cpp`: Sqr, Cube, Recip, Sqrt and Cbrt carry the token phase, red first; Root carries the latex phase.
- The existing `e^{ln …}` rows stay green, unchanged.

## Cost

Measured before and after with the commands of the findings, the after numbers added there and to the PR: the rows of `e` (`e^{70}`, `e^{1000}`, `e²`, `³√e`, `(e)⌄(3)`, `√(e)`), and rows whose base is not `e`, which now pass one more structural check before their kernel (`2^{70}`, `2²`, `³√2`, `√2`, `(2)⌄(3)`). `exp int:2` is about 180 ns slower than `²` on the double `e` today (1549 against 1369 ns, one run), while `e^{70}` was expected to be faster through exp. Measured after the fix (findings, 2026-12-05): `e^{70}` and `e^{1000}` are faster, and a root of `e` is slower (`(e)⌄(3)` 9238 against 13695 ns), since it runs Div and Exp where the old path ran one root; the human agent accepted that cost. No bound is set in advance; the numbers go to the human agent.
