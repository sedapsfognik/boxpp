# At-least-once delivery: a way to call, not a service feature (proposal)

Status: **proposal, for the owner's review.** It replaces section 7 of SERVICE_ARCHITECTURE.md (outboxes
declared in the spec, each with a `deliver…` override).

## The idea (the owner's)

An outbox is a guarantee that a request is delivered at least once. That is a property of a *call*, not
of a service: a call is made either now (its answer or its failure) or as a promise boxpp keeps. So the
generated client offers both ways:

```cpp
// now: as today — the answer, or why there is none
const boxpp::ClientResult<std::vector<Receipt>> receipts = ledgerAdmin_.httpAdminPostDepositApprove({…});

// at least once: written in this storage transaction, delivered after the commit, retried until done
tx.atLeastOnce(ledgerAdmin_).httpAdminPostDepositApprove({…});
```

## How it works

1. **Written with the change that causes it.** `tx.atLeastOnce(client)` returns the same generated client
   interface, writing instead of sending: one row in boxpp's `boxpp_outbox` table, through boxpp's
   `SqlTransaction`, so it commits or rolls back with the business rows. The row names the client
   (service and server), the endpoint, the serialized request and an optional ordering key; never a
   secret: auth is applied when the call is sent, from the client's settings, so a rotated key just
   works.
2. **The table is boxpp's**, the same columns everywhere (id, client, endpoint, request, ordering_key,
   status, attempts, next_attempt_at, last_error, created_at, delivered_at): a service that uses
   at-least-once calls adds it to its database with `tools/boxpp db new … --outbox`; the schema snapshot
   and sqlpp11 table stay the service's.
3. **Delivered right after the commit**, then by a retry job boxpp runs itself (no `chron/` key in the
   spec): backoff, oldest first, `FOR UPDATE SKIP LOCKED` so several instances share the work. One
   ordering key's calls go in order (billing: the payment's uuid).
4. **Events too.** A RabbitMQ publish is the same: `tx.atLeastOnce(events).publish(…)` — billing's
   `event_outbox` goes.

## What the receiver must give, and where the service still decides

- **Idempotency.** At least once means duplicates. The ledger is idempotent (idempotency keys). An
  endpoint that isn't says so in its spec (`idempotent: false`), and boxpp refuses an at-least-once call
  to it at compile time.
- **What "delivered" means.** By default: a 2xx is delivered, no answer / a timeout / a 5xx is retried, a
  4xx is refused. An endpoint whose 2xx can carry refusals (the ledger's 207 with a Receipt per item) gets
  a verdict from the service: `boxpp::Delivery verdictOf(const <Answer>&)` → Delivered, Retry or Refused.
- **A refusal is a business event.** The service overrides one hook, `onRefused(tx, call, answer)`, run in
  the transaction that records the refusal (billing closes a refused withdrawal hold there).

## What it replaces

| Today (billing) | With this |
| --- | --- |
| `ledger_posting` table, `LedgerOutbox` (deliver, deliverFor, deliverPending), `chron/ledger_outbox`, `LedgerPort::post` | `tx.atLeastOnce(ledgerAdmin_).…`, a verdict for the 207, `onRefused` |
| `event_outbox` table, `chron/event_outbox`, the publisher loop | `tx.atLeastOnce(events).publish(…)` |
| Section 7's `outbox/<name>` spec keys and generated `deliver<Name>` overrides | nothing: no declarations, no delivery code per outbox |

## Open points

1. **The retry job's settings** (interval, batch, backoff, give-up after N attempts → Refused?) live in the
   service's settings model (`outbox: OutboxSettings`, a boxpp model) once SETTINGS.md is in.
2. **Giving up.** At least once never gives up by default; a call refused by its verdict or a 4xx stops.
   Should a call that keeps failing (the receiver down for days) stop after a limit and be reported?
3. **Delivery right after the commit** runs on the request's thread (as billing does today) or on a boxpp
   worker: the worker keeps the request fast, the thread keeps the first delivery's latency predictable.
   I'd start on the request's thread, as today.
