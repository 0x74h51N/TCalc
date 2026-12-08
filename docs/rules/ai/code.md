# Code

## Use what exists before writing anything new

Nothing new is written until what is already here has been tried: not a function, not a class, not a file, not a layer, not a mechanism. Most duplication starts as one idea written twice and then updated once.

**Understand the flow before adding to it.** Before writing anything, trace the code path the change touches: who calls it, what it calls, and which existing APIs, tools and structures (in TCalc, Qt, the standard library or Boost) already take part in it. Start from `docs/architecture.md` and the docs of the subject (see [efficiency](efficiency.md#project-docs)). You must be able to say how the current code does the job today. A change made without that is a guess.

**Something new is never a second copy of something old.** If the new function, class, signal, helper or mechanism does what an existing one already does, under a different name or in a slightly different shape, it is not written; the existing one is used or extended. Before adding, name the existing code closest to it and say concretely what it cannot do.

Before writing, run the SPOKE check ([Search Prior Options, Keep Existing](../../glossary.md#spoke)), in this order:

1. Search for it. `grep -rn` over `src/` and `tests/` finds the function, the helper and the test in one pass.
2. Read what you found, including its header comment.
3. Extend before adding: an argument on an existing function is cheaper than a new function, a new function is cheaper than a new layer.
4. Check both sides of the app: the flat and the math display mode, the light and the dark theme, the Python and the native path where both exist.

When something does not fit, stop and report instead of inventing. The report says what you were trying to do, which existing code you tried by name, what it cannot do (concretely, not "it is not flexible enough"), and what you propose instead. Then wait for the human agent's decision.

- Do not invent new layers, forwarder functions, error kinds or user-facing messages. A function whose body is one call to another function is not a layer, it is a rename. An error the user sees uses the existing error kinds and the existing message table.
- Prefer concrete overloads to a generic catch-all. A generic function that must answer for every variant arm ends up answering wrongly for some; an arm that makes no sense should have no overload and fail to compile.

## Style

- Comments say why, not what. Usually the comment you were about to write is a better name. No multi-line docstrings on helpers; one line of why is the most a helper gets.
- When a comment wants paragraphs, it is a spec. Write it under `docs/superpowers/specs/` and keep the comment to a sentence.
- Commented-out code needs a marker and a reason (`TODO(...)` tied to an open question). Anything else is deleted; git remembers it.
- Two lines of work are written in two lines.
- DRY means one fact lives in one place. If a second copy is needed, derive it from the first. If it cannot be derived, write the check that fails when the copies drift. There is no third option.
- YAGNI: build what was asked and nothing standing next to it. No parameter no caller passes, no option nobody selected, no abstraction for a second case before there is a second case.
- KISS: the plainest thing that works, and the platform before a mechanism.
- Modular means one job, said in one sentence without the word "and". A caller understands a function without reading its internals. A file that has grown large is doing too much.
- Do not over-unify. Removing duplication means extracting a shared helper or hoisting the shared step, not forcing semantically different work into one generic engine. If two rules read different inputs, run in different phases or mean different things, they stay separate functions and the dispatch table stays thin. A shared context struct with optional fields that are "empty for most ops" is the smell.
- Shared code does not decide again what the caller already knows. The caller has told the cases apart (a `switch`, a dispatch on the kind), so it passes the ready `kind` or `op`, and something specific to one operation lives in that operation's row of the table, not in a `switch` inside a shared function. No widget, layout or function branches on which caller it has: a `mode` argument that only picks a look means there are two things, or the caller should pass the look.
- Types are as narrow as the values they hold. A parameter that takes one of a few values is an enum (or a `Literal`), not a `str` or an `int`. Narrowing and casts are in [Types and stubs](#types-and-stubs). `mypy` (`make typecheck`) is where this is enforced.
- Colors and fonts come from the theme. A color that can differ between themes is a named theme color, read by name; a font comes from the theme's fonts. A literal is allowed only where it does not depend on the theme, and it has to say why.
- No magic numbers anywhere (C++ and Python alike). Name numeric literals outside trivial `0`, `1`, `2`, `100` as `constexpr` (C++) or module-level `UPPER_CASE` constants (Python) with a one-line why, or read UI sizes, timings and radii from `config.toml` / `look.toml`. Native code enforces this with `cppcoreguidelines-avoid-magic-numbers`.
- No silent exception swallowing. Never catch bare `Exception` or `(...)` and quietly return a default (`[]`, `None`, `0`). Catch only the specific expected exception type; where user input (such as a bad theme) must not crash the app, log the failure with context (source, key, error) as `theme.py` does.
- Config values live in one place. Read UI numbers, timings and dimensions from `config.toml` / `look.toml` through their typed dataclasses, never `.get(key, fallback)` defaults duplicated in Python code.

## Types and stubs

Why every stub is generated is in [architecture.md](../../architecture.md#key-design-decisions); it is not repeated here.

- No hand-written `.pyi`. `stubs/calc_native.pyi` comes from `pybind11-stubgen`, `src/tcalc/core/ops.pyi` from `scripts/stubgen/`, beside its source so mypy reads it in place of `ops.py`. A wrong stub is fixed at its source, the binding or the generator, never in the `.pyi`. The hook rule `block-stub-edit` blocks file edits to any `.pyi`.
- Every bound function names its parameters with `py::arg`, and every type a signature uses is registered before it (the order note in `module.cpp`), so the stub has no `arg0` and no raw C++ type. A binding that returns `py::object` reaches the stub as `typing.Any`; it returns the concrete type.
- A native value never loses precision on the Python side: no `float()`, `int()`, `to_double()` or other conversion of a `Rational`, `BigReal` or `BigComplex`, and no cast to a narrower type. Formatting reads the value as it is.
- The Python side keeps the type native returned. `int`, `float` and `complex` appear only where native itself returns that arm of `tcalc::Value` (`std::int64_t`, `double`, `Complex`); any other number stays a `Rational`, `BigReal` or `BigComplex`.
- A `Collection` stays a `calc_native.Collection`, read through its own API (`len`, indexing, `preview()`, `kind`). It is not turned into a `list`, `tuple` or other Python container, and its items are not copied out to be worked on in Python.
- `CalcValue` mirrors `tcalc::Value`; it is generated from it, or a check fails when the two drift.
- No module is left unchecked and no import is silently `Any`. With `ignore_missing_imports` on `calc_native`, a missing `stubs/calc_native.pyi` turns the whole native module into `Any` and `make typecheck` still passes. A mypy exclusion or `ignore_missing_imports` carries its reason beside it. The mypy settings live in `pyproject.toml`, under `strict = true`; a check turned off for one module says why.
- Every function in `src/` annotates its parameters and its return, Qt overrides (`resizeEvent`, `paintEvent`) included.
- A value that can be anything is `object`. `Any` is only for what the type system cannot express, with a one-line reason.
- Narrowing is done with `isinstance` (in an `if` or an `assert`) or a `TypeIs` function, so the checker proves it; `cast` is not a narrowing tool. Every `# type: ignore` names its error code.
- Modern syntax: `X | None`, built-in generics (`list`, `dict`) and `collections.abc`, not `Optional`, `List`, `Dict`. Ruff's `UP` and `ANN` rules enforce it.

## Native C++

- Shared or helper code in the native core never goes into `pub/`. `pub/` is the public API of a layer (`ops.hpp`, `consts.hpp`, `parser.hpp`). Helpers go into that layer's `internal/helpers.hpp` (for example `src/native/lib/parser/internal/helpers.hpp`); create `internal/` if it does not exist yet.
- Every native target builds with `-Wall -Wextra -Wconversion -Wsign-conversion -Wold-style-cast` (`src/native/CMakeLists.txt`), so a conversion shows at build time, not first in the pre-push tidy. A build warning gets a real fix, like a tidy warning.
- No silent narrowing (C++ Core Guidelines ES.46). A conversion that can lose precision or range is never implicit: it goes through the named helpers in `value.hpp` (`to_double`, `as_double`, `rational_downcast`), or brace initialization, which rejects narrowing.
- Named casts only (ES.48 to ES.50): no C-style cast, no `const_cast`, no `reinterpret_cast`.
- Macros only where C++ has no substitute. `.clang-tidy` restricts macros to `^TCALC_` (used where an overload set cannot be passed to a template); prefer `constexpr`, templates and inline functions.
- A closed set is an `enum class` (`Arm`, `CollectionKind`), and a sum type is a `std::variant` visited with one overload per arm, never a `union` or a tag read by a `switch`. A `switch` that handles every value of an `enum class` names each one and has no `default`, so `-Wswitch` reports a value added later.
- In permanent code a tidy or lint warning gets a real fix, not a `NOLINT`. Do not disable a check globally in `.clang-tidy`; the only accepted setting is one the check itself documents, with its reason written beside it.
- In throwaway code that is scheduled for deletion, silence the warning instead of fixing it, unless the fix makes the code smaller.

## Security

- No unsafe deserialization or dynamic execution. Never use `pickle`, `eval`, `exec` or `compile` for new persistence or parsing; store user data as plain JSON or TOML validated through `typed_tables.build`. Existing history `pickle` is legacy and must not be copied.
- Constrain user-supplied paths. Any file path read from user input, settings or a custom `theme.toml` (such as a theme picture `file`) must be resolved (`Path.resolve()`) and checked to stay inside its expected root (`is_relative_to(root)`); reject `..` escapes and absolute overrides.
- No shell interpolation in scripts or subprocesses. Pass argument lists (`subprocess.run([...])`), never `shell=True` or interpolated command strings built from external or file-derived input.
- Bounded execution and native UB safety. Any native loop driven by user input checks `check_deadline()` so heavy input cannot freeze the app. Never pass unchecked signed values into UB-prone paths (`-INT64_MIN`, `std::gcd(INT64_MIN, ...)`, out-of-range `static_cast<int64_t>(double)`, out-of-bounds span indexing).
- No secrets or personal paths. Never leave tokens, keys or machine-specific home paths in committed code, themes, findings or logs.
