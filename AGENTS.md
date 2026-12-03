# TCalc

Rules for AI assistants working on this repository. Everything written into the repository is in English.

The rules are in the topic files listed at the end of this file.

Hook rules under `.agents/hooks/rules/` enforce the mechanical parts of these rules through `.agents/hooks.json` (`PreToolUse` via `.agents/hooks/check.py`). In tools that do not run `.agents/hooks.json`, follow the same rules by hand.

## Commands

- `make native-build`: build the native module in place and regenerate the stubs; run it after every C++ change and after switching branches.
- `make native-test`: native unit tests.
- `make py-test`: the whole Python suite, as separate pytest processes. The pre-push hook runs it; an assistant runs the tests of what it changed, and the whole suite only when it is really needed (see [tests](docs/rules/ai/tests.md)).
- `PYTHONPATH=src python -m pytest <file>`: one test file in isolation.
- `make typecheck` (mypy), `make py-lint` (ruff check and format check).
- `make py-benchmark`: performance benchmarks.
- `scripts/probe COMMAND`: one case on one Python or UI layer at a time; [docs/probe.md](docs/probe.md) says which command answers which question.
- `scripts/native_probe COMMAND`: one case on one native layer, without the binding; same doc.
- `make cpp-format`, `make py-lint-fix`: format the C++ and fix the Python lint; run both before a commit you make.
- The pre-commit hook runs format check, py-lint and typecheck. The pre-push hook runs the tests the pushed files need, by the rules CI uses (`scripts/changed_jobs`), and the tidy diff when they change native files.

## Where things are

- `src/native/`: the C++ core (tokenizer, evaluator, math kernels, value types), exposed to Python as `calc_native` through pybind11.
- `src/tcalc/`: the Python side, PySide6 UI and orchestration; it computes nothing itself.
- `docs/architecture.md`: the layers and the data flow from keystroke to result; `docs/data-flow.md`: worked examples of it. `docs/parser.md`: the parser. `docs/dev.md`: setup and requirements.
- `docs/superpowers/findings/`: recorded analysis, measurements and failed attempts, one file per subject, indexed in its `README.md`.
- `docs/CONTRIBUTING.md` and `docs/CODE_OF_CONDUCT.md`: the rules for human contributors.

## Loaded every session

The rules by topic, the setup and the architecture are listed below. Tools that follow `@path` imports load them automatically; other assistants read each file once at the start of the session and do not read them again with a tool.

@docs/rules/ai/conduct.md
@docs/rules/ai/bugs.md
@docs/rules/ai/psychosis.md
@docs/rules/ai/versions.md
@docs/rules/ai/code.md
@docs/rules/ai/tests.md
@docs/rules/ai/git.md
@docs/rules/ai/release.md
@docs/rules/ai/docs.md
@docs/rules/ai/subagents.md
@docs/rules/ai/efficiency.md
@docs/dev.md
@docs/architecture.md
