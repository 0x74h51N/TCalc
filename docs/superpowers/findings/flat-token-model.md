# Flat token model

## Tried and rejected by measurement (2026-09-09)

The idea: drop the nested child vectors of `LatexToken` and `ParenToken` and move to a flat token stream. It was built end to end (a one-pass `tokenize_flat` and a `build_tree` that rebuilt the tree from it, checked equal to master on 64k inputs), then measured, found to gain nothing, and the branch was dropped. Do not reopen it without a new measurement that changes the numbers below.

### The numbers

The same expression, `paren_sick`, median ms per layer, and what the flat model could save in it:

- Editor render (widgets): `105.0` ms; the flat model saves nothing here.
- Render (`expression_render`): `101.8` ms; nothing.
- Paint renderer: `2.5` ms; nothing.
- Tokenize: `0.37` ms; the walk goes from $O(n \cdot depth)$ to $O(n)$, never measured.
- Eval: `0.23` ms; the repeated shunt it removes is `0.03` ms.
- `build_math_nodes`: `0.081` ms; the repeated classify it removes is `0.02` ms.

The whole target was about `0.05` ms out of the about `103` ms the user waits: $0.05\%$. The shares look large inside eval ($12\%$) and render ($24$ to $60\%$), but their totals are small. The real cost is in building the `QWidget`s, which the paint renderer cuts from `102` ms to `2.5` ms, whatever the token model.

### Why it was a loss by design

While the tree is still needed, a flat stream is pure cost: the tree builder's only job is to undo it, so one pass becomes two. The implementation also missed its own spec, and the reviews did not catch it:

- `tokenize_flat` called itself recursively for iterated script bodies (`splice_group_content`), the very pattern it set out to remove.
- `build_tree_range` recursed per group, where the spec said one pass with a stack.
- `rebase_row` was a third walk, only to copy `tokenize`'s habit of restarting positions at every recursion.

### How to measure it

Calling `shunting_yard` or `classify_tokens` from Python to read their share is invalid: the binding's conversion cost drowns the signal and gives shares past $100\%$. Measure with a small C++ probe linked to the native core and `std::chrono`. The same probe served to compare against master, by building master's `parser.cpp` (`git show master:...`) beside the branch's.

### What the measured costs need instead

Both are fixed in the current tree model:

- In a single evaluation the cost is allocation, not the shunt: every row allocates a `normalize` vector, a `shunt_normalized` vector and an operand stack for `eval_rpn`, and a flat model would shunt the same tokens. Reusing the buffers is about 20 lines; PR #77 (`normalize into one flat buffer`) did half of it.
- In render, `build_row` calls `classify_tokens` at every level on a copy of the row (`classify_tokens` takes its argument by value, a second copy) and recomputes `has_latex_descendant`, `latex_indices` and `paren_indices`, though `ParenToken::has_latex_descendant` is already computed in tokenize and kept on the token. Taking a `std::span` and the ready flag removes it.
