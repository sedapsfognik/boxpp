"""Counters the PSP emulator answers on GET /stats: what billing asked, what the providers sent back to
billing and how billing answered, and the events account_service received. The load test prints them
at the end of a run."""

from __future__ import annotations

from collections import Counter, defaultdict
from typing import Any


class Stats:
    def __init__(self) -> None:
        self.calls: Counter[str] = Counter()  # "<psp> <call> <status we answered>"
        self.webhooks: Counter[str] = Counter()  # "<psp> <kind> <provider status> -> <billing's status>"
        self.webhook_failures: Counter[str] = Counter()  # gave up after every retry
        self.retries: Counter[str] = Counter()
        self.events: Counter[str] = Counter()  # "<routing key> <event>"
        self._webhook_ms: dict[str, list[float]] = defaultdict(list)

    def call(self, psp: str, name: str, status: int) -> None:
        self.calls[f"{psp} {name} {status}"] += 1

    def webhook(self, psp: str, kind: str, status: Any, answer: int, ms: float) -> None:
        self.webhooks[f"{psp} {kind} {status} -> {answer}"] += 1
        samples = self._webhook_ms[f"{psp} {kind}"]
        if len(samples) < 200_000:
            samples.append(ms)

    def as_json(self) -> dict[str, Any]:
        return {
            "calls": dict(sorted(self.calls.items())),
            "webhooks": dict(sorted(self.webhooks.items())),
            "webhook_failures": dict(sorted(self.webhook_failures.items())),
            "retries": dict(sorted(self.retries.items())),
            "events": dict(sorted(self.events.items())),
            "webhook_ms": {key: _percentiles(values) for key, values in sorted(self._webhook_ms.items())},
        }


def _percentiles(values: list[float]) -> dict[str, float]:
    ordered = sorted(values)

    def at(fraction: float) -> float:
        return round(ordered[min(len(ordered) - 1, int(fraction * len(ordered)))], 1)

    return {"count": len(ordered), "p50": at(0.5), "p95": at(0.95), "p99": at(0.99), "max": round(ordered[-1], 1)}
