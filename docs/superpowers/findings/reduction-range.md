# A reduction past double's range

## 2026-12-07, branch fix/reduction-range against master 79d182a (#253, #242)

Why a reduction of doubles did not widen on master: `promote_range` runs after every op, but `widen_escaped` requires the op's row to hold the wide arm, and a `reduce()` row holds only `Coll`. `outside_double_range` reads inf and the subnormal band, not the nan a compensated sum makes when its running sum reaches inf (the compensation adds `inf - inf`). `promote_range` reads a double or Complex result, not a Point. The wide arms were right all along: `sum((1e400,1),(1e400,1))` is `(2e+400, 2)`.

Two lifts of a double existed: `promote_item` (the Collection's join) read the double's binary value, `to_big` (a scalar op's lift) its shortest decimal, so `[0.1,1e400]` held `0.1000000000000000055511151231257827`. `promote_item` now calls `to_big` and `to_big_complex`.

### Tried and rejected: the rerun in `apply`

The first build widened in `apply`: `lift_items` lifted a collection (one item, the constructor joining the rest), `lift_to_big` and `lift_to_big_complex` took a Collection, `widen_escaped` counted `Arm::Coll` as wide. `apply` sees the collection, not the column, so its zero test ran a whole column again in BigReal for every ordinary 0: 1,000,000 items, Release, `sum`, `mean`, `median` of a zero-mean list 5.5 ms to 234 ms, `var` of a constant list 11 ms to 252 ms. Marking every reducer row `ExactZero` fixed the cost but left the underflow to the kernels anyway (only they see the total), a Point result still needed a part-by-part rule, and an overflow whose terms cancel came back as the inf (`sum(1e308,1e308,-1e308,-1e308)`). The rerun now lives in the kernels: `reduce_points` runs them per column, so a point needs nothing of its own.

### Facts measured on the way

- `std::isnormal(result)` false while the total is not 0 catches all four escapes in one test: inf, the compensated nan, a subnormal, an underflowed 0. `min`, `max` and an odd `median` select an item and need none (`min(5e-324,1)` is the float `5e-324`, as `5e-324` typed).
- `std` must read a subnormal variance before its square root: `std(2e-162,-2e-162)` was `3.1434555694052576e-162` (11 % off) because the root carried `1e-323` back into the normal range.
- A constant column's variance is 0 even when its mean rounds 1 ulp off: `var(1.9e-200,1.9e-200,1.9e-200)` has a nonzero deviation whose square underflows. Compare each item with the first, not the deviation with 0.
- A compensated sum can cancel to 0 across scales: `sum(1e40,1e20,1,-1e40,-1e20)` is `0.0` on master and branch; `1e40+1e20+1-1e40-1e20` written out is `-1e+20`. Precision, not range; nothing reads it.
- Boost.Multiprecision builds `cpp_dec_float_50` from an `__int128` exactly (throwaway `g++ -std=c++20` program: `(2^63 - 1) * 123457` gives `1138689841553980056804799`, as Python does), so no `cpp_int` step is needed.
- `BigComplex`'s part type is not `BigReal`: compare a part with `BigComplex::value_type("0.1")`; `BigReal(z.real()) == BigReal("0.1")` is false.
- `1e-320i+1e-320i` and `sum(1e-320i,1e-320i)` both give `1.999999999999999999999999999999999999999999999999999e-320i`: the 50-digit component's own last digit, #275.

### Precision against master

Probe tables of every `expr` row of `tests/py/e2e/test_eval_e2e.py`, binding layer, RAD, master's Release build against the branch's:

```bash
PYTHONPATH=src:scripts $V/python -m probes layers --test tests/py/e2e/test_eval_e2e.py::TEST --field expr --only binding --unit RAD --src $MASTER_SRC > old-TEST.txt
PYTHONPATH=src:scripts $V/python -m probes layers --test tests/py/e2e/test_eval_e2e.py::TEST --field expr --only binding --unit RAD > new-TEST.txt
PYTHONPATH=src:scripts $V/python -m probes grade old-TEST.txt new-TEST.txt
```

`test_native_eval_golden` 400 same, 11 changed; `test_bigreal_exact_results` 76 same; `test_bigreal_exact_held_digits` 81 same, 29 changed; `test_bigreal_close_results` 7 same, 5 changed; `test_reduction_result_text` 7 same, 6 changed. Every changed row is a case of the spec (`docs/superpowers/specs/2026-12-07-reduction-range-design.md`); no guard changed.

### Performance against master

`PYTHONPATH=$SRC $V/python -m pytest tests/benchmark/perf/test_collection_pipeline.py -k aggregation_assign -q -p no:cacheprovider --benchmark-json=...`, Release builds, both sides back to back, medians, 1,000,000 items: every op on every input x0.92 to x1.06 (`min` and `max`, whose code did not change, show the same band). `var` of an Int64 column past $2^{53}$ in BigReal: 11.1 ms to 154.6 ms (x13.9); replaced on 2026-12-08, below.

## 2026-12-08, the whole-branch review (#253, #242)

- A wide rerun in 50 digits loses a term the compensated double sum kept: `sum(1,1e-308,-1)` gave `0.0` (master `1e-308`), `sum(1e200,1e308,1e308,-1e308,-1e308)` `0.0`. The rerun now sums the lifted column with Neumaier over BigReal or BigComplex parts. Compensating every BigReal list's `sum` and `mean` was measured and dropped: 100,000 items `[1.5e400,2.5e400,...]`, 1.5 ms to 6.5 ms (x4, a throwaway timing script beside the benchmark: the benchmark has no BigReal input and the probe frame times one op on scalars).
- An Int64 variance read as double is wrong below $2^{53}$ too, where the items fit but the mean's half does not: `var(9007199254740992,9007199254740991)` is `1.0` on master, `0.5` exact; `var(4503599627370496,4503599627370497)` the same. The `double_holds` test on items missed it. Exact instead: `S` in `__int128`, each `n*x - S` in `__int128`, their squares in double over $n^2 (n - 1)$. It also ends the BigReal `0` of a constant column past $2^{53}$ and its x13.9.
- 1,000,000 items, Release, master and branch back to back (`-k "aggregation_assign and sick"`): x0.86 to x1.14 (`median-int`, whose code did not change, x1.14); `var` past $2^{53}$ x1.12, `var` int x1.13.
- `python -I` ignores `PYTHONPATH`: a timing run with it loads the installed module on both sides. Print `calc_native.__file__` before trusting a comparison.
