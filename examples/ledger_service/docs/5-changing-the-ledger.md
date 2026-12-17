# Changing the ledger

[← The API](4-api.md) · [The ledger](README.md)

**The ledger changes spec first.** A change to how money moves is written here, in these pages, in
words a product owner can review; then the machine-readable spec (YAML), the code and the tests
follow it, and the examples are regenerated from the running ledger. A reviewer reads the change to
the words and the change to the rows — not the C++.

- [The flow of a change](#the-flow-of-a-change)
- [What to touch, by kind of change](#what-to-touch-by-kind-of-change)
- [Operation versions](#operation-versions)
- [The review](#the-review)
- [Why the chart is not edited at runtime](#why-the-chart-is-not-edited-at-runtime)

## The flow of a change

1. **Words.** Edit the operation's page (its card, request, rules, refusals) or the catalogue. Add or
   change the story step that shows it (`examples/story.py`).
2. **Spec.** The YAML follows the words: enums (`protocol/spec/enums`), request models
   (`protocol/spec/models`), the endpoint (`protocol/spec/service/LedgerService.yaml`). The code that
   is generated from it (models, validation, routing, clients) needs no writing.
3. **Rule.** The operation (`src/service/<Operation>.cpp`: `LedgerService::plan<Operation>`, beside the method that posts it) and, if the flows
   or an account type change, the chart (`src/logic/operations/chart/StandardCatalog.cpp`).
4. **Tests.** The operation's test (`tests/<Area>Test.cpp`); a new operation also joins the
   random operation stream (`tests/support/Scenario.cpp`), so the property and differential
   tests run it.
5. **Database.** A catalogue change (a new account type, operation, reason) is a new migration
   (`tools/boxpp db new …`, then `tools/boxpp db snapshot examples/ledger_service`).
6. **Examples.** `examples/render.py` regenerates every example from the built service; the diff
   shows exactly which rows changed.

One pull request carries all of it, words first.

## What to touch, by kind of change

| Change | Pages | Spec and code | Database |
| --- | --- | --- | --- |
| **A new reason** | [reasons](2-catalogue.md#reasons) | `UpdateBalanceReason.yaml` | a migration seeding `ledger_reason` |
| **A new account type** | [account types](2-catalogue.md#account-types), the operations that use it | `AccountType.yaml`; its owner, ref, sign and notes in the chart; an account builder in `operations/Accounts.cpp` | a migration seeding `ledger_account_type` |
| **A new operation** | a section on its area's page, [the index](3-operations/README.md#all-operations), a story step | `LedgerOperation.yaml`, its request model, its endpoint, its flows in the chart, its operation, its method on `LedgerService` (`src/service/LedgerService<Area>.cpp`), its handler `src/HttpAdminPost….cpp`, its test, `COMPATIBILITY.md` | a migration seeding `ledger_operation` |
| **A rule of an operation** (who pays, how much, in which order) | its Rules and Refused when; the story step that shows it | the operation; its test; a new [version](#operation-versions) if history must tell the two apart | — |
| **An allowed flow** | the operation's card | the chart | — |
| **Whether an account type may go negative** | the catalogue | the chart | a migration (`ledger_account_type.allow_negative`) — and a look at existing balances: the reconciliation checks history against the current chart |
| **A new money type or currency** | [money](2-catalogue.md#money) | `MoneyType.yaml` / `Currency.yaml` (and, for a raked money type, its rake-points money type) | a migration seeding the catalogue table |
| **A field of a request** | the operation's Request | the model | — |

Numbers never change and are never reused: a retired value stays in its YAML as a comment.

## Operation versions

Every entry stores the version of the rule that posted it (all are version 1 today). Bump an
operation to a new version when a rule changes what the same request would post — a different
split, a new account — and the history must say which rule booked which entry. A change that only
refuses more, or renames, needs no new version.

## The review

A ledger pull request is reviewed in this order:

1. **The words**: is the rule right for the business? (product and developers)
2. **The rows**: the diff of the examples — every changed transfer, posting and balance — matches
   the words. (product and developers)
3. **The spec**: the YAML says the same as the words.
4. **The code**: the operation implements the rule; the test covers it, its refusals included.

Checklist:

- [ ] the operation's page and card say what the code does (operation, reason, key, links, flows)
- [ ] the story shows the change, and `examples/render.py --check` passes on the built image
- [ ] every new number is new (never a reused one), in YAML and in a migration
- [ ] money never appears or disappears: every new transfer has a source that may go negative, or
      a balance the operation checks
- [ ] a new refusal is in Refused when
- [ ] `COMPATIBILITY.md` maps every platform reason the change touches

## Why the chart is not edited at runtime

A back office that adds account types, operations or flows to the running ledger looks attractive.
The ledger doesn't allow it, for reasons that hold for any ledger:

- **A chart entry without code does nothing.** An operation is mostly its rule — debt first, the
  bonus's state, the overlay — and that is code. A runtime "new operation" is a name without a rule,
  unless the back office grows a rules language: a second, untested ledger engine.
- **History is read against the chart.** Entries are immutable and the reconciliation checks every
  account against the current chart. Turning "may go negative" off flags the accounts that went
  negative under the old rule; turning it on lets overdrafts in silently. An idempotent retry of an
  old request could post differently than the first time.
- **Every instance must agree at the same moment.** Each instance holds the chart in memory and
  refuses to start when the database disagrees with it; a change on the fly is a window where two
  instances apply different rules.
- **Money rules need review and tests.** A form that can open a flow `house_* → player_available`
  can print money. Change control (four eyes, tests, an audit trail of the rule itself) is what
  auditors expect of posting rules — and what this spec-first process gives.

What a back office can safely do, and what most "new entries" really are:

- **Instances are not chart changes.** A new campaign, tournament, table, bonus, aggregator or
  country needs no setup: it is a ref, and its accounts appear on first use.
- **Switches that only narrow**, stored, audited and versioned: turning an operation off (the
  chart's `enabled`), restricting its reasons or the services that may post it. They never let
  money move in a new way, only stop it.
- **Reading the chart**: these pages, rendered.
- **Drafting a change**: a form that writes the words and the YAML of a pull request, reviewed and
  deployed like any other.
