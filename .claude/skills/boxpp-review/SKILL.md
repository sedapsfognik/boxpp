---
name: boxpp-review
description: Review a boxpp change (diff, branch or PR) against the project's contracts - spec dialect, generated shape, core error model, service runtime invariants, settings contract, secrets and tests. Use when asked to review boxpp code or before calling a boxpp change finished.
---

# Review a boxpp change

1. Get the diff. List what it touches: generators, `core/`, `service/`, specs, the
   demo, docs.
2. Read the rules for those areas in `.claude/rules/`. Read the code around each
   change, not only the diff.
3. Check the priorities below in order. Report each finding with
   `file:line`, the concrete failure (input → wrong result) and a severity.
   Leave out anything you can't tie to a failure.

## Priorities

1. **Contract.** Changes to the spec dialect, the generated names and shapes, the
   `boxpp::` API, the macros or the settings fields are deliberate and called out.
   An owner decision ("Decided" in `spec-dialect.md`) is not reversed.
2. **Error model.** No `throw` anywhere, and nothing undefined (`cpp-code.md`, "No throw"
   and "No crash"; `tools/boxpp-nothrow` must pass): a `try` only around the library call
   it guards, with `// nothrow: <library>`; every `// safe:` marker justified; every
   dereference checked; new functions `noexcept`. No startup path that logs an error and
   carries on.
3. **Generator ↔ runtime ↔ tests in step.**
   - New emitted code has runtime support, a fixture and a test.
   - A new spec error has a Python test.
   - A removed form is rejected, not silently accepted.
4. **Runtime invariants.**
   - Auth → validate → time → handle → send.
   - A handler answers only through its generated `Result` (declared statuses), every
     boxpp error is a JSON `Error`, and a handler takes `S& service` first and only calls one
     method of it (no storage, SQL or logic in a handler; nothing global it reaches).
   - Only public handler macros in endpoint files.
   - Connection guards aren't leaked, and there is one `ServiceLifecycle`.
5. **Resources.** Declared in `resources:`, written in the key, required, used
   through the generated accessors.
6. **Secrets.** No keys, passwords, tokens or full bodies in code, logs, docs,
   settings examples, Terraform state or commits.
7. **Verification.**
   - The Docker build is green.
   - An adapter change is checked with both JSON adapters.
   - A SQL change is checked with both databases.
   - A transport change is live-tested.
   - Anything not run is stated.
8. **Docs.** The owning `.claude/rules/` file and `README.md` are updated (see the
   table in `CLAUDE.md`).
9. **Fit and style.** `boxpp::`, trailing-underscore members, 2-space Allman, the
   surrounding file's style, no self-evident comments, no generated code in git.

## Severity

- **High:** a contract break that isn't called out; a reversed owner decision;
  a `throw`, an unchecked access or a `// safe:` that isn't; an auth bypass or a reordered request pipeline; a
  secret leak; generated code committed; a settings break with no plan for
  consumers.
- **Medium:**
  - a missing test for a new rule or error
  - an adapter change checked with only one adapter
  - an untested transport
  - a fallback kept for a removed notation
  - docs that now state something false
- **Low:** style, comments, naming.

## Wisdom

Lessons from past reviews; add new ones here.

- The README and the old docs have drifted from the code before. Trust code, and
  flag the doc.
- The tools are one package behind one command (`tools/boxpp`): specs are read
  in `spec/` with PyYAML, files written in `emit/` with `write_file` and the
  banner. A change that adds another parser, type map, entry script or way of
  writing files goes the wrong way.
- The JSON adapter is chosen at compile time on purpose, and the Docker build
  covers only nlohmann.
- JWT checks only the signature and `exp`. Widening it is a security decision.
