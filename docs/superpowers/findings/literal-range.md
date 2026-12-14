# Literal range

## A literal past BigReal's exponent range (2026-12-14, master ec38dc6, #333)

- `parse_decimal_parts` read a literal's exponent with `std::stoll`, so a dot literal with an exponent past int64 (`1.5e9999999999999999999999`) threw `std::out_of_range` out of the evaluator. The app showed `Invalid inputs`: `controller.py` has an `except Exception` after the `CalculatorError` one, which hid the throw.
- Boost's `cpp_dec_float::rd_string` reads the exponent as `exponent_type` (int64 for TCalc's BigReal), then adds the shift that aligns the mantissa (`exp += n * cpp_dec_float_elem_digits10`). Near int64's edge the sum wraps, and the underflow check writes `zero()`: `scripts/native_probe literal 15e9223372036854775807` gave `BigReal 0`, `15e9223372036854775806` gave `inf`, `155e9223372036854775806` gave `0`. An exponent past int64 throws from `lexical_cast` instead, and `parse_real`'s catch kept the double (`1e9223372036854775808` was `float inf`).
- `std::numeric_limits<BigReal>::max_exponent10` is $2^{58}$ (`1 << (digits - 5)`). `1e288230376151711744` is held as a BigReal, but `1e288230376151711744·10` is `inf` and `1e288230376151711744-1e288230376151711744` is `0`.
- The multiprecision mode (#275) does not widen the exponent: it keeps the same BigReal, so a number like `1.5e9999999999999999999999` has no value in either mode.
- Decision: a literal whose leading exponent is past `max_exponent10` is `Invalid expression: Undefined`; one below `min_exponent10` is the double's `0.0`. The range is read in `parse_real` from the text, before the text reaches Boost.
