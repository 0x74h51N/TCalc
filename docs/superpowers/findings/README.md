# Findings

One line per findings file: the file, then the subject in a few words. Read this index before analyzing a subject; add a line when a new findings file is created.

- [theme-radius.md](theme-radius.md): why theme corner radii turn square (Qt drops a radius above half the short side), the tooltip's square window and QSS borders that drop the button frame.
- [picture-render.md](picture-render.md): the cost of re-rendering theme pictures when a resize pauses.
- [custom-pad-toolbar.md](custom-pad-toolbar.md): custom pad toolbar spin boxes and theme fonts.
- [ci-runtime.md](ci-runtime.md): CI job durations and how path-based skipping meets the required checks.
- [versioning.md](versioning.md): the version strings setuptools-scm gives in a tagged, untagged, archived and shallow checkout.
- [history-scrollbar.md](history-scrollbar.md): the black groove of a history item's horizontal scrollbar (#97).
- [window-resize-hang.md](window-resize-hang.md): the main window freezing while resized on two screens.
- [typed-config.md](typed-config.md): how config.toml and theme overrides reach the stylesheet and the Python reads (#104).
- [ui-test-isolation.md](ui-test-isolation.md): UI tests that pass in `make py-test` but fail when their file runs alone.
- [python-test-layers.md](python-test-layers.md): which modules load the native module, what the fake `calc_native` is really used for, and the test and mypy baselines (#205).
- [editor-dissolve-cursor.md](editor-dissolve-cursor.md): where Left, Right and Backspace move the cursor through a Math Widget, where it lands after a dissolve, and a failed fix (#184, #219).
- [complex-root.md](complex-root.md): where the complex root noise comes from, and the exactness and cost of pow, Newton, half turns and wider types on the root rows (#223, #225).
- [bigreal-domain.md](bigreal-domain.md): a negative BigReal under sqrt, root, ln and log is a math error instead of a BigComplex, and what works next to it (#226); Boost's BigReal and BigComplex inverse trig, hyperbolic and cube root measured (#229).
- [generated-stubs.md](generated-stubs.md): how `patch_stub` was removed, why `CalcValue` drift needs no extra check, and why `ops.pyi` sits beside `ops.py` (#108).
- [native-warnings.md](native-warnings.md): what the native warning flags found, and the Int64 retry path behind `dispatch` (#108).
- [combinatorics.md](combinatorics.md): the nPr and nCr loops against a Gamma closed form, accuracy and time by size (#248); factorial of a whole number, tgamma against Boost's table (#261); an integer just under itself in BigReal's guard digits through factorial, gamma, mod, intdiv, nCr, nPr and gcd, and Boost's division measured (#288); mod of exact operands, the int64 path and the BigReal retry (#262).
- [imaginary-range.md](imaginary-range.md): an imaginary literal past double's range, and the Cx arm results no range promotion widens (#239); an Int64 past 2^53 next to a complex lifted to BigComplex (#240).
- [native-abort.md](native-abort.md): what can end the process (a libstdc++ assertion), and the unchecked int64 conversions next to it, the native and Python smoke runs (#246, #247, #248, #249), and the INT64_MIN exponent that froze a Release build.
- [rational-overflow.md](rational-overflow.md): an exact Rational result past int64 retried in double, in Add, Sub, Mul, Div and Pow (#245), and `intdiv` past int64 (#252).
- [int64-min-reciprocal.md](int64-min-reciprocal.md): the three places a reciprocal of INT64_MIN throws `bad_rational`, and a root near 1 that loses its small part in double (#249, #231).
- [fractional-exponent.md](fractional-exponent.md): a fractional exponent rounded to double in the retry, its loss for a positive and a negative base, the corrected pow and its 1 ulp line, the exact angle, the correctly rounded paths left to #275, the parity of a root degree past 2^53 (#231), a rational root whose power is past int64 taken in BigReal before the kernel (#263), a negative exact base at an odd q read as its magnitude's power, and real first kept as the default (#230).
- [real-root.md](real-root.md): why the double and BigReal root is a power at every degree, the errors it leaves, and the cost and exactness of Newton, long double and cbrt.
- [result-text.md](result-text.md): where the result line lost digits (`to_double`, 16-digit bindings, zero padding), how Boost writes exact text without a double, a BigReal's text read back exactly, and the repeating decimal period (#244, #235, #255, #264, #282).
- [probe-tools.md](probe-tools.md): what `native_probe tokens` and `promote` do not show (the assignment peel, the real-first rewrite).
- [log-near-one.md](log-near-one.md): ln and log of a fraction near 1, the cast path against log1p from the exact parts, where each loses and the band where the candidate gains (#278).
- [macos-regressions.md](macos-regressions.md): where a long double path is a double path on arm64 macOS, and what it costs there, in the code and in designs.
- [exact-zero-rerun.md](exact-zero-rerun.md): an exact zero result reruns the op in BigReal, what it costs, and the IEEE underflow flag that tells it from an underflow (#300).
- [boost-190-guard-limb.md](boost-190-guard-limb.md): Boost 1.90 keeps the last limb of a cpp_dec_float product, so exact BigReal values print noise in their guard digits; four tests red locally.
- [e-power.md](e-power.md): every power of e reads e as a double, which form reaches which op, the error today and through exp, and the cost of exp against pow (#241).
- [reduction-range.md](reduction-range.md): why a reduction of doubles did not widen past the range, the two lifts of a double, the rerun tried in `apply` and moved into the kernels, and the precision and cost against master (#253, #242).
- [mod-trig-past-bigreal.md](mod-trig-past-bigreal.md): mod, sin, cos and tan read an operand's lowest digits, what BigReal holds past $10^{72}$, where Boost's sin stops ($1.57 \cdot 10^{49}$) and the BigReal DEG arm skips the turn, and the cost of a wide reduction (#291, #260).
- [modular-reading.md](modular-reading.md): what stays `needs multiprecision mode` after #291 and #260, which of it an exact integer read from the tokens or modular arithmetic answers (sums, products, quotients, factorials, towers, multiples of π, powers of i), and a negative base at a whole exponent past 2^64 that loses its sign (#337).
- [literal-range.md](literal-range.md): a literal whose exponent is past int64 or BigReal's exponent range, Boost's reader wrapping it into zero, and why the multiprecision mode cannot hold it (#333).
- [literal-reading.md](literal-reading.md): where a number literal is read after tokenize and why there (the port of the Python reader), what each read costs, and its share of a brute loop and of a single expression.
- [literal-one-pass-vs-master.md](literal-one-pass-vs-master.md): the `<charconv>` literal reader measured against `5d09a31` and master: iterated and single-eval benchmarks, and the read alone.
- [flat-token-model.md](flat-token-model.md): the flat token stream tried in place of nested Latex and Paren tokens, rejected by measurement (2026-09-09), and where the evaluation and render costs really are.
