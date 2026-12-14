# The API

[← Operations](3-operations/README.md) · [Changing the ledger →](5-changing-the-ledger.md)

The contract is `protocol/spec/service/LedgerService.yaml`; the C++ and TypeScript clients are
generated from it.

- [Servers](#servers) · [Values on the wire](#values-on-the-wire)
- [Posting: batches and receipts](#posting-batches-and-receipts)
- [Reads](#reads): [balances](#get-playersplayer_idbalances) · [an entry](#get-entriesjournal_entry_id) · [withdrawal revision](#get-playersplayer_idwithdrawal_revision) · [health](#get-health)
- [RabbitMQ](#rabbitmq) · [The schedule](#the-schedule) · [Statuses](#statuses)

## Servers

| Server | Port (local) | Serves | Auth |
| --- | --- | --- | --- |
| `public` | 9180 | reads | `X-API-Key` (except `GET /health`) |
| `admin` | 9181 | every posting, one endpoint per operation ([the list](3-operations/README.md#all-operations)) | `X-API-Key` |

## Values on the wire

- **Everything is a number or an enum**: currencies are ISO 4217 numbers (`978`), money types,
  providers, reasons and results are numbers. Strings are only ids (`table-7`, a uuid, an
  idempotency key) and free text (`actor`, `comment`).
- **Amounts are integers in minor units**, always inside a [`Funds`](2-catalogue.md#funds-and-money-configs)
  with their money type and currency.
- A request is checked against its model before anything runs ([request shapes](3-operations/README.md#request-shapes)).

## Posting: batches and receipts

Every posting endpoint takes a **JSON list** of its operation — one operation is a list of one — and
answers **207 Multi-Status** with a list of `Receipt`s in the same order:

| Field | Type | |
| --- | --- | --- |
| `result` | `PostingResult` | [what happened](1-how-the-ledger-works.md#results-and-refusals) |
| `journal_entry_id` | optional `JournalEntryId` | the entry: new (`Posted`), the first one (`AlreadyPosted`), the conflicting one (`IdempotencyConflict`); absent otherwise |
| `balances` | list of `AccountBalance` | `Posted` only: every account the entry moved, after it (`type_id`, `owner_id`, `money_type_id`, `currency_id`, `ref`, `balance`, `status_id`) |
| `error` | optional text | why it was refused |

Items are independent (each its own entry and transaction); a refusal of one item is its receipt,
never an HTTP error. A body that isn't a list of valid operations is 400 for the whole call
([batches](3-operations/corrections-and-refusals.md#batches)).

```sh
curl -s -X POST localhost:9181/p2p/transfer -H 'X-API-Key: …' -H 'Content-Type: application/json' \
  -d '[{"from_player_id":102,"to_player_id":103,"funds":{"money_type_id":1,"currency_id":978,"amount":7000},"idempotency_key":"p2p-bob-carol-1"}]'
```

## Reads

Reads come from committed data only.

### `GET /players/{player_id}/balances`

Every account the player owns, in every money type and currency, closed ones included (status 2),
counters included (rake points, bonus allowance and flags). The client decides what to show: a
player-facing total is usually `player_available`; `player_withheld` is shown apart.

<!-- example:read-balances -->

`GET /players/101/balances` → **200**

```json
{
  "accounts": [
    {
      "balance": 2930,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "",
      "status_id": 1,
      "type_id": 1
    },
    {
      "balance": 0,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "",
      "status_id": 1,
      "type_id": 9
    },
    {
      "balance": 0,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "",
      "status_id": 1,
      "type_id": 4
    },
    {
      "balance": 0,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "00000000-0000-4000-8000-000000000007",
      "status_id": 1,
      "type_id": 5
    },
    {
      "balance": 0,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "wl-1",
      "status_id": 2,
      "type_id": 2
    },
    {
      "balance": 0,
      "currency_id": 978,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "table-7",
      "status_id": 2,
      "type_id": 3
    },
    {
      "balance": 55000000,
      "currency_id": 978,
      "money_type_id": 1003,
      "owner_id": 101,
      "ref": "",
      "status_id": 1,
      "type_id": 27
    },
    {
      "balance": 0,
      "currency_id": 2001,
      "money_type_id": 4,
      "owner_id": 101,
      "ref": "T-100-table-1",
      "status_id": 2,
      "type_id": 3
    },
    {
      "balance": 1080,
      "currency_id": 840,
      "money_type_id": 1,
      "owner_id": 101,
      "ref": "",
      "status_id": 1,
      "type_id": 1
    }
  ],
  "player_id": 101
}
```

<!-- /example -->

### `GET /entries/{journal_entry_id}`

One entry with its transfers and postings (404 if there is none).

<!-- example:read-entry -->

`GET /entries/1` → **200**

```json
{
  "id": 1,
  "idempotency_key": "00000000-0000-4000-8000-000000000001:deposit_approved",
  "operation_id": 1,
  "operation_version": 1,
  "postings": [
    {
      "account": {
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:0",
        "type_id": 70
      },
      "amount": -10000,
      "balance_after": -10000,
      "seq": 1
    },
    {
      "account": {
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "type_id": 1
      },
      "amount": 10000,
      "balance_after": 10000,
      "seq": 1
    }
  ],
  "reason_id": 5,
  "service": "ledger_service",
  "transfers": [
    {
      "amount": 10000,
      "from": {
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "Skrill:0",
        "type_id": 70
      },
      "to": {
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "type_id": 1
      }
    }
  ]
}
```

<!-- /example -->

### `GET /players/{player_id}/withdrawal_revision`

The entry of the player's **latest withdrawal request**, in any currency (`revision` absent if they
never asked). It only grows, so a reader that remembered an older value knows a withdrawal was
requested since: the casino uses it to refuse settling an old bonus that a withdrawal overtook.

<!-- example:read-withdrawal-revision -->

`GET /players/107/withdrawal_revision` → **200**

```json
{
  "player_id": 107,
  "revision": 48
}
```

<!-- /example -->

### `GET /health`

`200 {"status": "ok"}`, without a key.

## RabbitMQ

The payments service publishes payment events; the ledger posts them like their HTTP twins — the
same model, the same operation, **the same idempotency key** — so a payment that arrives both ways is
one entry.

| | |
| --- | --- |
| Queue | `payment_events`, bound to exchange `payments.events`, routing key `payment.#` |
| Messages | `DepositApproved` (`"event": "deposit_approved"`), `WithdrawalPaid` (`"event": "withdrawal_paid"`): the request models plus `event` |
| Answer | `EntryPosted` (`journal_entry_id`, `result`, `idempotency_key`) on exchange `ledger.events`, routing key `ledger.entry_posted` |

| Outcome | The message is |
| --- | --- |
| `Posted`, `AlreadyPosted` | acknowledged; `EntryPosted` published |
| `Unavailable` | requeued (the database will come back; the posting is idempotent) |
| any refusal | rejected, not requeued, and logged as an error: it needs a person (no dead-letter queue yet) |

## The schedule

| Job | When | Does |
| --- | --- | --- |
| `chron/reconcile` | every minute, and at start | re-checks the [invariants](1-how-the-ledger-works.md#reconciliation-the-invariants); a violation is logged as an error |

## Statuses

| Status | When |
| --- | --- |
| 200 | a read |
| 207 | a posting batch, whatever its items' results |
| 400 | the request breaks its model (the whole batch) |
| 401 | no or a wrong API key |
| 404 | `GET /entries/{id}` of an entry that doesn't exist; an unknown path |
| 503 | a read the database couldn't answer |
