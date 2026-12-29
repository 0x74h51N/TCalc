# Closed forms: repeated decisions out, wrong answers fixed

Issue #368, milestone "First release", on the branch `fix/closed-form-sums`, which starts at master `2a3f2d2`.

`classify_walk` stays. The one walk with two readers was built and taken back by the human agent on 2026-12-28: it made sums such as `\sum_{n=1}^{1000} √(2)*n` run term by term (7 us to 2.6 ms) and cost an exception for each angle that has no closed form. It is not part of this design.

## The flow today

1. `iterate` reads the limits and asks `rpn_of` for the body. `rpn_of` calls `shunting_yard`, which runs `normalize` (implicit multiplication, runs of signs, the body's boundary) and then the shunt. The body is flat RPN from here on.
2. `try_closed_form` hands that RPN to `classify_walk`, which folds it into one term in n: a constant, a polynomial, `c*r^{n}` or a sine or cosine of a polynomial. A row nested in a token (a bracket, a side of a fraction, an argument) is still infix, so it is shunted there.
3. A constant the walk has no rule for (`√(2)`, `ln(5)`) goes to `eval_rpn`, the evaluator, on its own tokens.
4. The formula runs on values, not on tokens. The power sum is exact rational arithmetic in `faulhaber_sum`. The geometric, trigonometric and product formulas call `apply` for their steps, the function `eval_rpn` itself calls for an op; a product that stays within the integers' bound is one exact fraction, and a periodic sine is read from the calculator's table of exact half turns. Outside a loop the ops run in BigReal and the finished value is rounded (section 5 of `2026-12-28-sum-bugs-design.md`). No token is built, so nothing goes through `normalize`, the shunt or the RPN walk a second time.
5. With no term, `iterate` evaluates the same RPN once for each n.

So the ops of a formula are the evaluator's own, and the choice of the formula and the exact sums are the closed forms' work. What is repeated is in steps 2 and 3.

## What is repeated

| Repeated | Where | What it breaks |
| --- | --- | --- |
| normalize's question "may an implicit multiplication follow this token" is asked to find how many tokens a constant covers | classify_walk, ends_operand | an unclosed bracket takes the operator after it |
| the evaluator skips a bracket that was never opened; classify_walk sends it to the evaluator alone, as a constant | classify_walk, paren_element | a stray close raises |
| a row that is only searched for n has its number literals read | classify_walk with look | the wrong error comes first |
| nested rows are shunted by classify_walk, again by the evaluator for a constant, and again by the loop; an inner sum does it on every step of the outer loop | shunting_yard instead of rpn_of, the row tables turned off, one table for each loop | time |
| the two errors for a power that is too large are the same throw written twice | affine_pow | nothing |
| the check behind every scalar_mul and scalar_div for a product of more than six symbols | ten places | such an angle runs term by term |

Looked at and not a repetition: `faulhaber_sum`, `periodic_trig_sum` and `poly_div_exact` have no counterpart in the calculator; `rat_pow` works on big rationals, which the calculator's power does not take; `unwrap_paren` in `exact.cpp` peels brackets in a loop and refuses other shapes than `classify_walk` does; `token_term` calls `literal_value`, `const_value` and `resolve_name` and copies none of them.

## Bugs and their tests

All rows are in the tree. On master 31 of them are red: 15 native, 16 end to end.

| Bug | Input | Expected | Master | Rows |
| --- | --- | --- | --- | --- |
| unclosed bracket | \sum_{n=1}^{3} n*ln(2 | 4.1588830833596715 | Pop operand, not operand in stack. | closed-sum-unclosed-call, -paren, -list |
| stray close | \sum_{n=1}^{3} (n*2)) | 12 | Operand stack empty | closed-sum-stray-close |
| first error | \sum_{n=1}^{3} max(u, 1e99999999999999999999) | undefined variable u | Undefined | closed-sum-first-error-in-a-call, trig-argument-first-error, -error-before-a-stray-sign, -empty-point-first |
| division by zero hidden by a zero | \sum_{n=1}^{3} ln(1)/(n-2) | Math error | 0 | sum-zero-double-over-a-zero-divisor |
| zero loses its type | \sum_{n=1}^{3} ln(1)*2^{n} | double 0.0 | Rational 0 | a zero double over the variable, a zero double times a power, closed-geo-zero-bigreal-coefficient |
| division by zero hidden in an angle | \sum_{n=0}^{3} sin(n/n) | Math error | a number | five rows of angle declines |
| type of a power sum | \sum_{n=1}^{12} 30^{n} | Rational | int | whole powers whose last ratio step passes int64 |
| angle past 2^{53} | \sum_{n=10^{16}}^{10^{16}+2} sin((√2)*n) | 0.7779799128551437, and needs multiprecision mode until 2026-12-28 | a wrong number | closed-trig-irrational-slope-past-2-53, -slope-from-below-minus-2-53, -phase-past-2-53; past 2.2e33 the four closed-trig rows -past-bigreal-digits, and inside a loop closed-trig-limits-past-2-53-in-a-loop |
| small slope past int64 | \sum_{n=10^{20}}^{10^{20}+2} sin(√(2)/10^{15}*n) | a value | needs multiprecision mode | closed-trig-small-double-slope-past-int64, closed-trig-limit-past-a-double, trig-bigreal-slope-past-int64 |
| more than six symbols | sin(n*π*e*φ*τ*c*h*G*10^{35}) | closes | term by term | two rows of constant part |
| constant evaluated twice | six sums, each in the next under ^{1/2} | about 0.3 ms | 16 ms | three rows "is evaluated once" |

Cases with no row yet, all wrong on master and right with this design; the plan adds them:

- `\sum_{n=1}^{3} sin(n*√(2`: an unclosed bracket in an angle.
- `\sum_{n=1}^{3} n*√(2))`: a stray close after a constant.
- `\prod_{n=1}^{3} n*ln(2`, `\prod_{n=1}^{3} ln(2))` and `\prod_{n=1}^{3} ln(1)/(n-2)`: the same three in a product, which had no row at all.

## Design

### 1. How many tokens a part covers

Only a sum, a product and a logarithm with a base take the token after them. That fact is the first half of `ends_operand` today. It becomes `takes_next_term`, which `ends_operand` calls for normalize and `classify_walk` calls for the part's length. `classify_walk` asks normalize's question no more, and `helpers.hpp` declares `takes_next_term` in place of `ends_operand`.

### 2. A bracket that was never opened

`classify_walk` skips it, as the evaluator does.

### 3. A row that is only searched

With `look` set, a number and a constant are not read. The evaluator meets their errors in its own order.

### 4. Each row is shunted once

`classify_walk` takes nested rows from `rpn_of`. The row tables are on while the closed form is tried, and each loop has its own. A row of one token is read where it stands. No row the closed form reads is freed while it is tried any more, so the scope that turned the tables off goes. That scope was there because a freed row's address could be taken by a later one.

### 5. Zeros and divisors

- `ct_geo` keeps the zero it was given, with its type.
- `poly_div_exact` keeps the zero it was given too.
- `note_zeros` notes every n of the range at which a divisor can be zero, for a divisor of any degree and a range of any size. Between two n where `p(n+1) - p(n)` changes sign a polynomial only rises or only falls, so the n where it changes sign itself are found by halving, degree by degree (`sign_changes`). The search stays within the bound of the zeros, 1 + the largest coefficient over the leading one, and stops at the time limit.
- The polynomial does not say whether such an n is a zero: `√(2)` and `1e-1` leave its coefficients rounded. The evaluator does. Where a quotient that divides evenly can hide one, in an angle or under an inexact zero, the body is evaluated at the noted n and as many n on each side as the degree, since zeros can be in a row, and a division by zero there is the loop's own Math error. This happens after the whole body is read, so an error the loop meets first still comes first: `sin((n-2)/(n-2)+u)` says "undefined variable u".
- A body with exact terms keeps its removable singularities, which the roadmap lists: `(n-2)/(n-2)` is 1 at 2 and `0/(n-2)` is 0.

### 6. Angles and types

- A double slope or phase raises "needs multiprecision mode" where the angle reaches $2^{53}$ (`require_angle_digits`). Since 2026-12-28 a closed form computes in BigReal and its limit is 2.2e33; $2^{53}$ is left for one inside a loop (section 5 of `2026-12-28-sum-bugs-design.md`). The limit is on the angle, not on n, so a small slope past int64 has an answer. A sum with no sine or cosine and a slope that is exact have no such limit.
- `trig_sum` has one formula for every slope. `trig_at` adds two exact angles exactly, takes the other one alone where one is 0, and joins any other pair by the angle-sum identity.
- `geometric_sum` adds its result to the loop's own Rational `0`.

### 7. Products past six symbols

`scalar_mul` and `scalar_div` go on by the value when a product has more than six symbols, as `scalar_add` does for unlike ones. They always answer, and the ten checks go.

### 8. A constant is evaluated once

`(C)^{1/2}` read `C` while it was classified and again inside the whole, so nested sums doubled it at each level, and a body that went to the loop evaluated it once more for each term. A constant is still evaluated where it is met, so errors keep their order. Its value is kept by its first token (`LoopTables::constants`), and `walk_rpn` takes it from there instead of evaluating the operand again.

- The values belong to one run of one loop. In `\sum_{a=1}^{3} \sum_{b=1}^{3} (b*√(a)+tan(b))` the constant of the inner sum changes with `a`, so an inner loop has its own values and shares only the shunted rows.
- Only one operand is kept, not an op over constants: `(√(2)+√(3))%` has no token of its own.
- A constant after the first part with no closed form is kept too, without its value: the loop evaluates it where it meets it, the first time, so errors keep their order. Until 2026-12-29 it was evaluated for each term, and `tan(n)*(\sum_{m=1}^{1000} tan(m))` took 346 ms over 1000 terms where the same product the other way round took 1.

The first plan kept the tokens and evaluated later. That was turned down before it was built: `max(u,1)+n/0` would say "Math error" for "undefined variable u".

## Decisions (human agent, 2026-12-28)

- There is no limit on lines. What is not written is a second copy, a function that does the job of another in other code, and a check without a red case. A fix that needs more code gets it.
- A constant evaluated twice is the last task, by itself.
- The four rows "symbol slot overflow declines" change: those sums close now, with the same values.
- `sin((n^{2}+n-6)/(n^{2}+n-6))` over 1 to 3 is a Math error: it is 0/0 at 2.
- The row of `1e-15*n^{7}` stays and asks for the type the closed form gives. Since 2026-12-28 that is a double, the loop's own type.
- `0/(n-2)` stays an exact `0`, as on master. It is the same family as `(n-2)/(n-2)`, which gives 3.

## Not a bug

`\sum_{n=1}^{400} 1e-15*n^{7}` is a BigReal `82741.58932586668` from the closed form and a double `82741.58932586669` from the loop. The closed form's is the exact value: the powers add up to `82741589325866680000`. The row "a double times powers that add up past int64" asked for the type double and nothing else. It asked for a BigReal then. Since the closed form rounds its finished value (2026-12-28) both are doubles, and the row asks for a double again.

## Out of scope

- One walk for the evaluator and the closed forms.
- An angle that reads n through another op, `sin(floor(n))`, `sin(max(n,0))`, `sin((n+1)!/n!)` (#370). It runs term by term with the right value, as on master.
- An inner sum that reads n (#369), the closed forms of #329, a sine alone past its digits (#371), and the 1 to 2 ulp differences of #275.

## Measured

Measured on the branch against master `2a3f2d2`, before the closed forms went to BigReal. The numbers of the branch as it is now are in `2026-12-28-sum-bugs-design.md`.

- Tests: every row is green, 14168 native and 1500 end to end. The four "symbol slot overflow" rows are red until they are changed. No other row changed.
- Sweeps against the loop, 211120 sums: 58 with another value, 102 on master. 56 of the 58 have n around $10^{16}$; in the other two the angle is past $2^{53}$.
- No sum that closes on master was found to run term by term: of 6106 sums over 200 terms the 325 that close on master close, and so do eleven quotients in n, which those do not contain. An earlier form of section 5 declined every divisor it could not clear, and `sin(n^{2}/n^{2}*n)` went from 0.008 to 4.3 ms; rows of the plan hold this.
- Every check of the design was taken out by itself. The plan lists the row that goes red for each. Adding and multiplying two constants as scalars had no such row and no gain beyond the noise, and is left out.

Times are for the whole sum, Release, in ms:

| Input | master | design |
| --- | --- | --- |
| \sum_{n=1}^{1000} √(2)*n | 0.0077 | 0.0071 |
| \sum_{n=1}^{1000} sin(2)*n | 0.0040 | 0.0039 |
| \sum_{n=1}^{1000} sin(√(2)*n+1) | 0.0086 | 0.0087 |
| \sum_{n=1}^{1000} sin(n^{2}/n^{2}*n) | 0.0075 | 0.011 |
| \sum_{n=1}^{1000} sin((√(2)*n^{2})/(√(2)*n)) | 0.0192 | 0.026 |
| \sum_{n=1}^{1000} ln(1)/n | 0.0031 | 0.0054 |
| \sum_{a=1}^{1000} \sum_{b=1}^{10} √(2)*b | 0.0104 | 0.0100 |
| \sum_{a=1}^{1000} \sum_{b=1}^{1} sin(floor(a*b/2)) | 1.99 | 1.83 |
| \sum_{a=1}^{1000} \sum_{b=1}^{1} sin(b*(a+tan(b))) | 2.92 | 2.38 |
| \sum_{a=1}^{1000} \sum_{b=1}^{1} sin(max(a*b,2)) | 2.10 | 1.58 |
| \sum_{a=1}^{1000} \sum_{b=1}^{10} tan((a+b)/(a+2)) | 45.1 | 41.5 |
| \sum_{n=1}^{1000} sin(floor(n)) | 0.38 | 0.39 |
| six sums around \sum_{m=1}^{1100} ln(m), each under ^{1/2} | 16.9 | 0.31 |
| \sum_{a=1}^{100} (a*(\sum_{m=1}^{1100} ln(m))+tan(a)) | 25.7 | 0.32 |
| \sum_{n=1}^{1000} (n*√(ln(5)+2)+tan(n)) | 0.98 | 0.58 |
| \sum_{n=1}^{1000} sin((n+1)/2), closed forms off | 2.98 | 2.83 |
