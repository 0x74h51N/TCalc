# An exact zero reruns the op in BigReal

## 2026-12-02, master e0c7c67 (#300)

`promote_range` reruns an op in BigReal when its double result is `0.0` and no operand is zero (`escaped_double_range`, `eval.cpp:156`); only ops with `Trait::ExactZero` (Add, Sub, Mod) skip it. `scripts/native_probe apply OP OPERAND --time 2001`, one run each: `ln dbl:1` 10058 ns against `ln dbl:2` 1396; `log dbl:1` 15921; `acos dbl:1` (RAD) 3793; `acosh dbl:1` 16944; `floor dbl:0.5` 6811 against `floor dbl:1.5` 1329; `trunc dbl:0.5` 6803; `ceil dbl:-0.5` 6829.

The IEEE underflow flag tells the two apart. A throwaway C++ program (`g++ -O2`, glibc, x86-64) calling the kernels of `src/native/build/native/libcalc_core.a` through `ops::kernel_of`, flags cleared before each call: `ln(1.0)`, `log(1.0)`, `acos(1.0)`, `acosh(1.0)`, `floor(0.5)`, `trunc(0.5)`, `ceil(-0.5)` give 0 with neither inexact nor underflow; `exp(-1000)`, `exp(-745.2)`, `1e-200*1e-200`, `1e-300/1e300`, `0.5^2000`, `10^-400`, `sqr(1e-200)`, `percent(1e-322)`, the root of `1e300` at `-0.01`, and Boost.Math's `gamma(-200.5)` and `gamma(-1000.5)` give 0 or -0 with both. Cost: `fetestexcept(FE_UNDERFLOW)` 5.5 ns, `feclearexcept(FE_UNDERFLOW)` 49 ns; clearing the flags around every kernel call takes an 8 ns `ln` call to 105 ns.

Not checked: a kernel that narrows a BigReal to a double (`convert_to<double>` gives 0 below `DBL_MIN` without the flag); complex results; Apple's libm.
