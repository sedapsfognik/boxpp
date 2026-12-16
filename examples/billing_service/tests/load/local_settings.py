#!/usr/bin/env python3
"""Writes the settings of a local end-to-end stack (local.sh): the ledger's, billing's and the PSP emulator's,
from the services' example settings and psps.json.tftpl (the template Terraform renders for DigitalOcean),
so the three agree on every URL, key and secret.

    local_settings.py <out dir> <p2pay public key PEM file> <p2pay private key PEM file>

Hosts are the containers' names on local.sh's Docker network. Stdlib only.
"""

from __future__ import annotations

import json
import secrets
import string
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
BILLING = HERE.parent.parent
LEDGER = BILLING.parent / "ledger_service"

POSTGRES = "bl-postgres"
RABBITMQ = "bl-rabbitmq"
LEDGER_HOST = "bl-ledger"
BILLING_HOST = "bl-billing"
PSP_EMULATOR_HOST = "bl-psp-emulator"


def database(user: str, password: str, name: str, pool: int) -> dict:
    return {"host": POSTGRES, "user": user, "password": password, "database": name, "port": 5432, "debug_on": False, "pool_size": pool}


def rabbitmq() -> dict:
    return {
        "host": RABBITMQ, "port": 5672, "vhost": "/", "username": "guest", "password": "guest", "tls": False, "heartbeat": 60,
        "loop_pause": 100, "publish_timeout": 5000, "reconnect_first_backoff": 1000, "reconnect_max_backoff": 30000,
    }


def quiet(http: dict, api_key: str) -> dict:
    """An HTTP server's settings with every 2xx unlogged (logging every request costs CPU under load)."""
    return {**http, "api_key": api_key, "log_request": False, "log_200": False, "threads_count": 16, "keep_alive_requests": 1000}


def main() -> int:
    out, public_pem, private_pem = Path(sys.argv[1]), Path(sys.argv[2]).read_text(), Path(sys.argv[3]).read_text()
    out.mkdir(parents=True, exist_ok=True)
    keys = {name: secrets.token_hex(16) for name in ("ledger_public", "ledger_admin", "billing_public", "billing_admin", "billing_callbacks", "account", "rates")}
    secret = secrets.token_hex(8)

    ledger = json.loads((LEDGER / "config/settings.example.json").read_text())
    ledger["base"]["chron_enabled"] = True
    ledger["public_http"] = quiet(ledger["public_http"], keys["ledger_public"])
    ledger["admin_http"] = quiet(ledger["admin_http"], keys["ledger_admin"])
    ledger["ledger_postgres"] = database("ledger", "ledger", "ledger_db", 16)
    ledger["ledger_replica_postgres"] = database("ledger", "ledger", "ledger_db", 4)
    ledger["payments_rmq"] = rabbitmq()

    template = string.Template((HERE / "psps.json.tftpl").read_text())
    psps = json.loads(template.substitute(
        psp_emulator=f"http://{PSP_EMULATOR_HOST}:9300",
        callbacks=f"http://{BILLING_HOST}:9282",
        secret=secret,
        p2pay_public_key=json.dumps(public_pem),
    ))

    billing = json.loads((BILLING / "config/settings.example.json").read_text())
    billing["base"]["chron_enabled"] = True
    billing["public_http"] = quiet(billing["public_http"], keys["billing_public"])
    billing["admin_http"] = quiet(billing["admin_http"], keys["billing_admin"])
    billing["callbacks_http"] = quiet(billing["callbacks_http"], keys["billing_callbacks"])
    billing["billing_postgres"] = database("billing", "billing", "billing_db", 16)
    billing["events_rmq"] = rabbitmq()
    billing["ledger_admin"] = {"base_url": f"http://{LEDGER_HOST}:9181", "api_key": keys["ledger_admin"], "timeout": 10000}
    billing["ledger_public"] = {"base_url": f"http://{LEDGER_HOST}:9180", "api_key": keys["ledger_public"], "timeout": 10000}
    billing["account_service"] = {"base_url": f"http://{PSP_EMULATOR_HOST}:9300/account", "api_key": keys["account"], "timeout": 5000}
    billing["exchange_rates"] = {"base_url": f"http://{PSP_EMULATOR_HOST}:9300/exchange", "api_key": keys["rates"], "timeout": 5000}
    billing["psps"] = psps
    for limits in ("global_deposit_limits", "global_withdrawal_limits"):  # per player; a load player does one flow
        billing[limits] = {"daily": 10**11, "weekly": 10**11, "monthly": 10**11}

    psp_emulator = {
        "port": 9300,
        "billing_callbacks": f"http://{BILLING_HOST}:9282",
        "public_url": f"http://{PSP_EMULATOR_HOST}:9300",
        "account_service_api_key": keys["account"],
        "exchange_rates_api_key": keys["rates"],
        "psps": psps,
        "p2pay_private_key": private_pem,
        "behaviour": {"intermediate_statuses": {"fourbill": False}},  # FourBill's pending nudge: billing's bug 7 (README)
        "events": {"url": f"amqp://guest:guest@{RABBITMQ}:5672/", "exchange": billing["events_exchange"]},
    }

    for name, settings in (("ledger", ledger), ("billing", billing), ("psp_emulator", psp_emulator)):
        (out / f"{name}.json").write_text(json.dumps(settings, indent=2))
    (out / "keys.env").write_text("".join(f"{name.upper()}_KEY={value}\n" for name, value in keys.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
