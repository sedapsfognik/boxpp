# At-least-once delivery: a way to call, not a service feature (proposal)

Status: **implemented** (accepted 2026-12-15, with the open points decided as recommended: "Decided"
below; "Implemented" at the end says where each piece is). It replaces section 7 of SERVICE_ARCHITECTURE.md (outboxes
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

## Decided (the owner, 2026-12-15)

1. **The retry job's settings** (interval, batch, backoff) are an `outbox: OutboxSettings` field (a boxpp
   model) of the service's settings model (SETTINGS.md).
2. **A call never gives up on its own**: only a refusal (its verdict, or a 4xx) stops it; a call that keeps
   failing is logged loudly (attempts and last error) every time it is retried past a threshold.
3. **The first delivery runs on the request's thread**, right after the commit, as billing does today.
4. **401, 403, 408 and 429 are retried, not refused** (decided 2026-12-15, after the implementation): a
   wrong or rotating key, or a busy receiver, must never refuse a call for good; every other 4xx refuses.

## Implemented

- **The call**: `tx.atLeastOnce(client[, orderingKey]).<endpoint>(…)` on `boxpp::SqlTransaction` returns the
  client's generated `<Service><Server>AtLeastOnce` (`emit/cpp_client.py`): the client's endpoints and
  parameters, the request models built by their validators, the call written as JSON (`body`, `query`,
  `path`, `headers`; never a credential) through `boxpp::OutboxWriter`. Its failure is the write's.
  `tx.atLeastOnce(rmqClient).publish(exchange, routingKey, message)` is `boxpp::RmqAtLeastOnce`.
- **The table**: `tools/boxpp db new <service> <resource> <name> --outbox`; boxpp reads and writes it
  with libpq (`PostgresOutboxStore`), never through the service's sqlpp11 table.
- **Delivery**: a commit hook. The service builds one `boxpp::Outbox` (its database, `OutboxSettings`,
  a generated `<Service><Server>Sender` per client); its storage begins each `SqlTransaction` with it, and
  `commit()` delivers what the transaction wrote, on its thread and connection. The retry job is
  registered by the Outbox on the service's chron scheduler (`boxpp_outbox`, `runOnStart`).
- **Verdicts**: `boxpp::Delivery` (`Delivered`, `Retry`, `Refused`, a reason). The default
  (`boxpp::deliveryOf`) retries a 401 and a 403 too, beside no answer, a 5xx, a 408 and a 429: the key is
  the client's settings', applied at send time, so a call made while a key is wrong or being rotated
  goes through once it is right ("a rotated key just works"); a 401 refused would end it for good. Every
  other 4xx is refused. A 207 endpoint's verdict comes from the service through the generated
  `<Service><Server>Verdicts`; `onRefused(tx, call, refusal)` is a `BaseService` virtual.
- **Idempotency**: `idempotent: false` deletes the endpoint's at-least-once method.
- **Billing** writes its ledger postings and events this way (examples/billing_service/docs/HANDOVER.md).
