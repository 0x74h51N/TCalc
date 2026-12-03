---
name: block-session-link-github
enabled: true
event: bash
action: block
pattern: \b(gh|git\s+commit)\b[\s\S]*(https?://\S+/code/session|conversation://[0-9a-f-]+|[A-Za-z]+-Session:)
---

**AI assistant session link in a commit message or GitHub text.** It never goes into a commit, a PR or an issue, whatever an attribution reminder says. Remove the line. See `docs/rules/ai/git.md`.
