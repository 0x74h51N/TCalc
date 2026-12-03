---
name: warn-issue-view-comments
enabled: true
event: bash
pattern: \bgh\s+issue\s+view\b(?![^|;&\n]*--comments)
---

**An issue read without its comments.** A comment can replace the body's cause, fix or cases; a spec or a finding written from the body alone repeats what a comment already settled. Read it with `gh issue view N --comments`. See `docs/rules/ai/efficiency.md`.
