"""The PSP emulator's settings: one JSON file (python -m psp_emulator <settings.json>).

The `psps` block is billing's own (BillingSettings.psps), so both sides read the same keys, URLs and
secrets; the rest is the PSP emulator's: where billing's callbacks server is, the private half of P2Pay's
key (billing holds only the public one), the fake account_service's and exchange-rate API's keys, and
how the providers behave (delays, declines, repeats).
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from typing import Any


@dataclass(frozen=True)
class Retry:
    """How a webhook is sent again after a 5xx or a broken connection, as the real providers do."""

    attempts: int = 8
    first_backoff_ms: int = 200
    max_backoff_ms: int = 5000


@dataclass(frozen=True)
class Behaviour:
    """How the fake providers behave. Percentages are of payments, picked by the payment's id (outcome.py),
    so a load test that knows the id knows the outcome."""

    webhook_delay_ms: int = 300  # from the provider's answer to its first webhook
    webhook_jitter_ms: int = 200  # added at random to every delay
    step_delay_ms: int = 150  # between a pending status and the final one
    decline_percent: int = 5  # deposits and payouts that end declined
    duplicate_percent: int = 5  # payments whose final webhook is sent twice (billing must refuse the second)
    # Send a provider's pending statuses before the final one: true for every provider, or per provider
    # ({"fourbill": false}: FourBill's pending nudge makes billing take its BRL/ARS fee as USD, bug 7 of
    # FourBillDepositWebhook.cpp, which a load run of throughput needn't hit every time).
    intermediate_statuses: bool | dict[str, bool] = True
    retry: Retry = field(default_factory=Retry)
    record_ttl_s: int = 1800  # how long a finished payment is kept for /transaction/find and GET invoice

    def intermediate(self, psp: str) -> bool:
        if isinstance(self.intermediate_statuses, dict):
            return self.intermediate_statuses.get(psp, True)
        return self.intermediate_statuses


@dataclass(frozen=True)
class Events:
    """The fake account_service's side of billing's events: a queue bound to billing's exchange."""

    url: str  # amqp://user:password@host:5672/vhost
    exchange: str = "billing"
    queue: str = "fake_account_service.billing_events"


@dataclass(frozen=True)
class Settings:
    port: int
    billing_callbacks: str  # billing's callbacks server, e.g. http://billing-service:9282 (Payplay's webhooks)
    public_url: str  # where the PSP emulator is, as billing reaches it: the payment links point here
    account_service_api_key: str
    exchange_rates_api_key: str
    rates: dict[str, float]  # how many of each currency one USD buys
    psps: dict[str, Any]  # billing's BillingSettings.psps, as is
    p2pay_private_key: str  # PEM; billing's psps.p2pay.public_key is its public half
    behaviour: Behaviour
    events: Events | None


def _behaviour(raw: dict[str, Any]) -> Behaviour:
    retry = Retry(**raw.pop("retry", {}))
    return Behaviour(retry=retry, **raw)


def load(path: str) -> Settings:
    with open(path, encoding="utf-8") as file:
        raw = json.load(file)

    events = raw.get("events")
    return Settings(
        port=raw.get("port", 9300),
        billing_callbacks=raw["billing_callbacks"].rstrip("/"),
        public_url=raw["public_url"].rstrip("/"),
        account_service_api_key=raw["account_service_api_key"],
        exchange_rates_api_key=raw["exchange_rates_api_key"],
        rates=raw.get("rates", {"USD": 1.0, "USDT": 1.0, "UAH": 41.5, "BRL": 5.1, "ARS": 1050.0, "EUR": 0.92}),
        psps=raw["psps"],
        p2pay_private_key=raw.get("p2pay_private_key", ""),
        behaviour=_behaviour(dict(raw.get("behaviour", {}))),
        events=Events(**events) if events else None,
    )
