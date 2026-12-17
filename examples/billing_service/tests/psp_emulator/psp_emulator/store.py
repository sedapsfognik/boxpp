"""The payments the fake providers know, in memory, forgotten a while after they finish.

One PSP emulator process holds them all: FourBill's /transaction/find and Payplace's GET invoice must reach
the process that created the payment, so the PSP emulator runs as one replica (README.md).
"""

from __future__ import annotations

import asyncio
import time
from dataclasses import dataclass, field
from typing import Any


@dataclass
class Payment:
    psp: str  # p2pay, payplay, fourbill, payplace
    kind: str  # deposit or withdrawal
    id: str  # the provider's own id
    reference: str  # billing's transaction uuid (P2Pay: the search request id)
    request: dict[str, Any]  # what billing sent, as received
    status: Any = None  # the provider's current status, in its own vocabulary
    finished_at: float | None = None
    extra: dict[str, Any] = field(default_factory=dict)


class Store:
    def __init__(self, ttl_s: int) -> None:
        self._ttl_s = ttl_s
        self._by_id: dict[tuple[str, str], Payment] = {}
        self._by_reference: dict[tuple[str, str], Payment] = {}

    def add(self, payment: Payment) -> None:
        self._by_id[(payment.psp, payment.id)] = payment
        self._by_reference[(payment.psp, payment.reference)] = payment

    def by_id(self, psp: str, payment_id: str) -> Payment | None:
        return self._by_id.get((psp, payment_id))

    def by_reference(self, psp: str, reference: str) -> Payment | None:
        return self._by_reference.get((psp, reference))

    def finish(self, payment: Payment) -> None:
        payment.finished_at = time.monotonic()

    def __len__(self) -> int:
        return len(self._by_id)

    async def expire_forever(self) -> None:
        while True:
            await asyncio.sleep(60)
            cutoff = time.monotonic() - self._ttl_s
            for key, payment in list(self._by_id.items()):
                if payment.finished_at is not None and payment.finished_at < cutoff:
                    del self._by_id[key]
                    self._by_reference.pop((payment.psp, payment.reference), None)
