# Agent Entrypoints

Passive, ready-to-install agent guidance for boxpp core. Nothing here is installed
automatically except that the repository root already carries an **activated**
`AGENTS.md`, which merges this folder's copy with the service runtime's
(`docs/service/project-guidelines/agent-entrypoints/AGENTS.md`).

Suggested installs:

- root `AGENTS.md` — already activated; keep it in sync with this folder's copy
- copy `CLAUDE.md` to repo root for Claude-style agents if desired
- copy `cursor-rules/*.mdc` into `.cursor/rules/` **only when explicitly asked**

Keep entrypoints aligned with:

- `docs/core/project-guidelines/README.md`
- `docs/core/project-guidelines/08-pr-review-and-change-actualization.md`
- `docs/core/ai/review-guidelines.md`

Do not add secrets, workspace-only paths, or personal tokens (this repo has none).
