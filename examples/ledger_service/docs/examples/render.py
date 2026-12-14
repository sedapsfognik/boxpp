#!/usr/bin/env python3
"""Renders the documentation's examples from a real ledger.

Runs the story in story.py against a running ledger_service on an empty database, one operation
at a time, and writes what each operation did - its request, its receipt and every row it wrote -
into the documents, between <!-- example:<id> --> and <!-- /example --> markers. The numbers in
the docs are therefore the ledger's own, and a change to a rule shows up as a diff of the rows.

    docs/examples/render.py            # reset the database, run the story, rewrite the docs
    docs/examples/render.py --check    # the same, but fail (exit 1) when a document would change
    docs/examples/render.py --dump F   # the same, but write every example to F instead

The service and its database come from docs/examples/README.md (a second service on ports
19180/19181 over the database ledger_docs, next to the local environment).
"""

import json
import os
import re
import subprocess
import sys
import urllib.error
import urllib.request

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import story  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.dirname(HERE)

ADMIN = os.environ.get("LEDGER_DOCS_ADMIN", "http://localhost:19181")
PUBLIC = os.environ.get("LEDGER_DOCS_PUBLIC", "http://localhost:19180")
ADMIN_KEY = os.environ.get("LEDGER_DOCS_ADMIN_KEY", "secret-api-key-change-in-production")
PUBLIC_KEY = os.environ.get("LEDGER_DOCS_PUBLIC_KEY", "public-api-key-change-in-production")
POSTGRES_CONTAINER = os.environ.get("LEDGER_DOCS_POSTGRES", "ledger-service-postgres-ledger")
DATABASE = os.environ.get("LEDGER_DOCS_DATABASE", "ledger_docs")

# --- the database ----------------------------------------------------------------------------


def sql(query):
    """Rows of `query` as a list of dicts."""
    wrapped = f"SELECT coalesce(json_agg(t), '[]'::json) FROM ({query}) t"
    out = subprocess.run(
        ["docker", "exec", "-i", POSTGRES_CONTAINER, "psql", "-U", "ledger", "-d", DATABASE, "-At", "-v", "ON_ERROR_STOP=1", "-c", wrapped],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    return json.loads(out)


def execute(statement):
    subprocess.run(
        ["docker", "exec", "-i", POSTGRES_CONTAINER, "psql", "-q", "-U", "ledger", "-d", DATABASE, "-v", "ON_ERROR_STOP=1", "-c", statement],
        check=True,
        capture_output=True,
        text=True,
    )


def reset():
    """An empty journal: every account, entry, transfer and posting gone, ids from 1 again."""
    execute(
        "TRUNCATE ledger_reconciliation_checkpoint, ledger_posting, ledger_transfer, ledger_journal_entry_link,"
        " ledger_journal_entry, ledger_account RESTART IDENTITY CASCADE"
    )


CATALOG = {}
SHARDED = set()  # account types whose ref is a shard


def load_catalog():
    for table in ["account_type", "journal_template", "reason", "link_type", "money_type", "currency", "account_status"]:
        CATALOG[table] = {row["id"]: row["code"] for row in sql(f"SELECT id, code FROM ledger_{table}")}
    shard = sql("SELECT id FROM ledger_ref_type WHERE code = 'shard'")[0]["id"]
    SHARDED.update(row["id"] for row in sql(f"SELECT id FROM ledger_account_type WHERE ref_type_id = {shard}"))


def accounts():
    return {row["id"]: row for row in sql("SELECT id, type_id, owner_id, money_type_id, currency_id, ref, balance, seq, status_id FROM ledger_account ORDER BY id")}


def max_id(table):
    rows = sql(f"SELECT coalesce(max(id), 0) AS m FROM {table}")
    return rows[0]["m"]


# --- HTTP ------------------------------------------------------------------------------------


def call(method, base, key, path, body=None):
    data = None if body is None else json.dumps(body).encode()
    request = urllib.request.Request(base + path, data=data, method=method, headers={"X-API-Key": key, "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(request) as response:
            return response.status, json.loads(response.read() or b"null")
    except urllib.error.HTTPError as error:
        text = error.read()
        try:
            return error.code, json.loads(text)
        except ValueError:
            return error.code, text.decode()


# --- words -----------------------------------------------------------------------------------

MONEY_TYPE_WORDS = {
    "RealMoney": "",
    "PlayMoney": "play ",
    "TournamentMoney": "tournament money ",
    "TournamentChips": "chips ",
    "Token": "token ",
    "Allowance": "allowance ",
    "BonusSlot": "slot ",
    "RakePointsRealMoney": "points ",
}


def money(row):
    money_type = CATALOG["money_type"][row["money_type_id"]]
    currency = CATALOG["currency"][row["currency_id"]]
    if money_type == "TournamentChips" and currency == "TournamentChip":
        return "chips"
    if money_type == "PlayMoney" and currency == "PlayMoneyChip":
        return "play money"
    return (MONEY_TYPE_WORDS.get(money_type, money_type + " ") + currency).strip()


def account_name(row):
    words = [CATALOG["account_type"][row["type_id"]]]
    if row["owner_id"]:
        words.append(f"p{row['owner_id']}")
    if row["ref"]:
        words.append(f"shard {row['ref']}" if row["type_id"] in SHARDED else row["ref"])
    return " · ".join(words)


def account_label(row):
    return f"#{row['id']} {account_name(row)}"


def code(table, value):
    return f"{value} {CATALOG[table][value]}"


PAYMENT_UUID = re.compile(r"00000000-0000-4000-8000-0{10}(\d\d)")


def cell(value):
    """A table cell: the story's payment uuids as tx-NN (the docs' conventions say so)."""
    if value is None or value == "":
        return ""
    return PAYMENT_UUID.sub(r"tx-\1", str(value)).replace("|", "\\|")


def table(header, rows):
    lines = ["| " + " | ".join(header) + " |", "|" + "|".join(["---"] * len(header)) + "|"]
    for row in rows:
        lines.append("| " + " | ".join(cell(value) for value in row) + " |")
    return "\n".join(lines)


def compact_json(value):
    """A request as the docs show it: one item per line."""
    if isinstance(value, list):
        if not value:
            return "[]"
        return "[\n" + ",\n".join("  " + json.dumps(item, separators=(", ", ": ")) for item in value) + "\n]"
    return json.dumps(value, indent=2)


RESULT_WORDS = {
    1: "Posted",
    2: "AlreadyPosted",
    3: "NothingToPost",
    4: "InsufficientFunds",
    5: "AccountClosed",
    6: "PreconditionFailed",
    7: "IdempotencyConflict",
    8: "Invalid",
    9: "Unavailable",
}


def receipt_words(receipt):
    words = f"`{receipt['result']} {RESULT_WORDS.get(receipt['result'], '?')}`"
    if receipt.get("journal_entry_id"):
        words += f", journal entry **{receipt['journal_entry_id']}**"
    if receipt.get("error"):
        words += f" — “{receipt['error']}”"
    return words


# --- one example -----------------------------------------------------------------------------


def balance_change(before, after):
    if before is None:
        return f"new → {after}" if after != 0 else "new, 0"
    return f"{before} → {after}" if before != after else str(after)


def render_rows(first_entry, accounts_before):
    """Everything the operation wrote after `first_entry` (entries with a bigger id)."""
    entries = sql(
        "SELECT id, template_id, template_version, reason_id, service, idempotency_key, request_hash, metadata,"
        f" reverses_journal_entry_id, actor, comment FROM ledger_journal_entry WHERE id > {first_entry} ORDER BY id"
    )
    now = accounts()
    parts = []
    if entries:
        with_reverses = any(e["reverses_journal_entry_id"] for e in entries)
        with_actor = any(e["actor"] for e in entries)
        with_metadata = any(e["metadata"] for e in entries)
        header = ["id", "template", "reason", "idempotency_key"]
        header += ["reverses"] if with_reverses else []
        header += ["actor", "comment"] if with_actor else []
        header += ["metadata"] if with_metadata else []
        rows = []
        for e in entries:
            row = [f"**{e['id']}**", code("journal_template", e["template_id"]), code("reason", e["reason_id"]), f"`{e['idempotency_key']}`"]
            row += [e["reverses_journal_entry_id"]] if with_reverses else []
            row += [e["actor"], e["comment"]] if with_actor else []
            row += [f"`{json.dumps(e['metadata'])}`" if e["metadata"] else ""] if with_metadata else []
            rows.append(row)
        parts.append("`ledger_journal_entry`\n\n" + table(header, rows))

        links = sql(f"SELECT journal_entry_id, type_id, ref FROM ledger_journal_entry_link WHERE journal_entry_id > {first_entry} ORDER BY journal_entry_id, type_id, ref")
        if links:
            parts.append(
                "`ledger_journal_entry_link`\n\n"
                + table(["journal_entry_id", "type", "ref"], [[l["journal_entry_id"], code("link_type", l["type_id"]), l["ref"]] for l in links])
            )

        transfers = sql(f"SELECT id, from_account_id, to_account_id, amount, group_ref FROM ledger_transfer WHERE journal_entry_id > {first_entry} ORDER BY id")
        if transfers:
            with_group = any(t["group_ref"] for t in transfers)
            header = ["id", "from", "to", "amount"] + (["group_ref"] if with_group else [])
            rows = []
            for t in transfers:
                row = [t["id"], account_label(now[t["from_account_id"]]), account_label(now[t["to_account_id"]]), t["amount"]]
                row += [t["group_ref"]] if with_group else []
                rows.append(row)
            parts.append("`ledger_transfer`\n\n" + table(header, rows))

        postings = sql(
            "SELECT id, transfer_id, account_id, seq, amount, balance_after FROM ledger_posting"
            f" WHERE journal_entry_id > {first_entry} ORDER BY id"
        )
        if postings:
            parts.append(
                "`ledger_posting`\n\n"
                + table(
                    ["id", "transfer", "account", "seq", "amount", "balance_after"],
                    [[p["id"], p["transfer_id"], account_label(now[p["account_id"]]), p["seq"], f"{p['amount']:+d}", p["balance_after"]] for p in postings],
                )
            )

    changed = []
    for account_id, row in now.items():
        before = accounts_before.get(account_id)
        if before is not None and before == row:
            continue
        status_before = CATALOG["account_status"][before["status_id"]] if before else None
        status_after = CATALOG["account_status"][row["status_id"]]
        status = status_after if status_before in (None, status_after) else f"{status_before} → **{status_after}**"
        seq = row["seq"] if before is None or before["seq"] == row["seq"] else f"{before['seq']} → {row['seq']}"
        changed.append([account_label(row), money(row), balance_change(before["balance"] if before else None, row["balance"]), seq, status])
    if changed:
        parts.append("`ledger_account` (new or changed rows)\n\n" + table(["account", "money", "balance", "seq", "status"], changed))
    if not parts:
        parts.append("_No rows written._")
    return parts


POSTED_ENTRIES = {}


def resolved(value):
    """`value` with every "@<step id>" replaced by the journal entry that step posted."""
    if isinstance(value, str) and value.startswith("@"):
        return POSTED_ENTRIES[value[1:]]
    if isinstance(value, list):
        return [resolved(item) for item in value]
    if isinstance(value, dict):
        return {key: resolved(item) for key, item in value.items()}
    return value


def run_step(step):
    step = dict(step, body=resolved(step.get("body")))
    accounts_before = accounts()
    first_entry = max_id("ledger_journal_entry")
    if step.get("get"):
        status, answer = call("GET", PUBLIC, PUBLIC_KEY, step["get"])
        if isinstance(answer, dict):
            answer.pop("debug_data", None)  # boxpp's per-request debug fields, different every run
        text = f"`GET {step['get']}` → **{status}**\n\n```json\n{json.dumps(answer, indent=2)}\n```"
        return text, status, answer
    status, answer = call("POST", ADMIN, ADMIN_KEY, step["post"], step["body"])
    lines = [f"`POST {step['post']}`\n\n```json\n{compact_json(step['body'])}\n```"]
    if isinstance(answer, list):
        if len(answer) == 1:
            lines.append(f"**{status}** — receipt: {receipt_words(answer[0])}")
        else:
            lines.append(f"**{status}** — receipts:\n\n" + "\n".join(f"{n}. {receipt_words(r)}" for n, r in enumerate(answer, 1)))
    else:
        lines.append(f"**{status}**\n\n```json\n{json.dumps(answer, indent=2)}\n```")
    rows = render_rows(first_entry, accounts_before)
    lines.append("**Rows written**\n\n" + "\n\n".join(rows))
    if isinstance(answer, list):
        lines.append("<details><summary>The full response</summary>\n\n```json\n" + json.dumps(answer, indent=2) + "\n```\n\n</details>")
    return "\n\n".join(lines), status, answer


def check_expectation(step, status, answer):
    """A step names what it expects (a result per item); a surprise stops the run."""
    expected = step.get("expect")
    if expected is None:
        return
    if isinstance(expected, int) and not isinstance(answer, list):
        if status != expected:
            raise SystemExit(f"step {step.get('id') or step.get('post')}: expected HTTP {expected}, got {status}: {answer}")
        return
    results = [r["result"] for r in answer] if isinstance(answer, list) else None
    wanted = expected if isinstance(expected, list) else [expected]
    if results != wanted:
        raise SystemExit(f"step {step.get('id') or step.get('post') or step.get('get')}: expected {wanted}, got {status} {answer}")


# --- the documents ---------------------------------------------------------------------------

MARKER = re.compile(r"(<!-- example:([a-z0-9-]+) -->\n)(.*?)(<!-- /example -->)", re.S)


def fill(examples, check):
    changed = []
    seen = set()
    for folder, _, files in os.walk(DOCS):
        for name in sorted(files):
            if not name.endswith(".md"):
                continue
            path = os.path.join(folder, name)
            with open(path) as f:
                text = f.read()

            def replace(match):
                example = match.group(2)
                seen.add(example)
                if example not in examples:
                    raise SystemExit(f"{path}: no example {example} in story.py")
                return match.group(1) + "\n" + examples[example] + "\n\n" + match.group(4)

            new = MARKER.sub(replace, text)
            if new != text:
                changed.append(os.path.relpath(path, DOCS))
                if not check:
                    with open(path, "w") as f:
                        f.write(new)
    unused = sorted(set(examples) - seen)
    return changed, unused


def main():
    check = "--check" in sys.argv
    load_catalog()
    reset()
    examples = {}
    for step in story.STEPS:
        text, status, answer = run_step(step)
        check_expectation(step, status, answer)
        if step.get("id") and isinstance(answer, list) and answer and answer[0].get("journal_entry_id"):
            POSTED_ENTRIES[step["id"]] = answer[0]["journal_entry_id"]
        if step.get("id"):
            examples[step["id"]] = text
    if "--dump" in sys.argv:
        with open(sys.argv[sys.argv.index("--dump") + 1], "w") as f:
            for example, text in examples.items():
                f.write(f"\n\n======== {example}\n\n{text}\n")
        return
    changed, unused = fill(examples, check)
    if unused:
        print("examples no document shows: " + ", ".join(unused))
    if check and changed:
        print("out of date: " + ", ".join(changed))
        sys.exit(1)
    print(("would change: " if check else "rewrote: ") + (", ".join(changed) or "nothing"))


if __name__ == "__main__":
    main()
