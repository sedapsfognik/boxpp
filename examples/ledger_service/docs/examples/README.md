# The examples

Every "Rows written" block in these pages is produced by the ledger itself:

| File | Is |
| --- | --- |
| `story.py` | the story: one HTTP call per step, in order, each with the result it expects; a step with an `id` is shown in the pages |
| `render.py` | runs the story against a ledger on an empty database and writes each step's request, receipt and rows between its `<!-- example:<id> -->` markers |
| `up.sh` | starts that ledger: the database `ledger_docs` beside the local environment's, and a second service on ports 19180/19181 |

## Regenerating them

With the local environment up (`tools/boxpp-terraform -chdir=examples/ledger_service/infra/local apply`)
and the image built from the code you're documenting:

```sh
docker build -f examples/ledger_service/docker/Dockerfile.builder -t ledger-service --progress=plain .
examples/ledger_service/docs/examples/up.sh
examples/ledger_service/docs/examples/render.py
```

`render.py` empties the `ledger_docs` tables first, so every run starts from account 1 and entry 1.
It stops at the first step whose result isn't the one the story expects: a rule change that alters
the story has to change the story too.

`render.py --check` rewrites nothing and fails when a page would change: the pages are in step with
the code. `render.py --dump FILE` writes every example to one file instead.

`up.sh down` stops the service and drops the database.

## Writing a step

```python
post("/p2p/transfer", {"from_player_id": 102, "to_player_id": 103, "funds": funds(7000), "idempotency_key": "p2p-bob-carol-1"}, POSTED, "p2p-transfer"),
```

Then put `<!-- example:p2p-transfer -->` and `<!-- /example -->` where the page shows it. `expect`
is one `PostingResult` per item (`[POSTED, NO_FUNDS]` for a batch of two), or an HTTP status for a
call that isn't a batch; `"@<step id>"` in a body is the journal entry that step posted.
