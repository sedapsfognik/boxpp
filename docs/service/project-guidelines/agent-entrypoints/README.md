# Agent Entrypoints

Passive, ready-to-install agent guidance for the boxpp service runtime. Nothing here
is installed automatically except that the repository root already carries an
**activated** `AGENTS.md`, which merges this folder's copy with boxpp core's
(`docs/core/project-guidelines/agent-entrypoints/AGENTS.md`).

Suggested installs:

- root `AGENTS.md` — already activated; keep it in sync with this folder's copy
- copy `CLAUDE.md` to repo root for Claude-style agents if desired
- copy `cursor-rules/*.mdc` into `.cursor/rules/` **only when explicitly asked**

Keep entrypoints aligned with:

- `docs/service/project-guidelines/README.md`
- `docs/service/project-guidelines/08-pr-review-and-change-actualization.md`
- `docs/service/ai/review-guidelines.md`

Do not add secrets, workspace-only paths, or personal tokens.
