"""Sending webhooks to billing the way the providers do: after the provider has answered billing's call,
after a delay, retried on a 5xx or a broken connection with a growing backoff, and once more after the
final one for some payments (a provider resending is normal, and billing must refuse the repeat).

A flow is the statuses a payment goes through, each a webhook: `run_flow` sets the payment's status (what
FourBill's /transaction/find and Payplace's GET invoice answer) before sending each one.
"""

from __future__ import annotations

import asyncio
import logging
import random
import time
from dataclasses import dataclass
from typing import Any, Callable

import aiohttp

from .config import Behaviour
from .outcome import sent_twice
from .stats import Stats
from .store import Payment, Store

log = logging.getLogger("psp_emulator.webhooks")


@dataclass(frozen=True)
class Webhook:
    method: str
    url: str
    body: bytes | None
    headers: dict[str, str]


# Builds the webhook for a payment at its current status.
WebhookOf = Callable[[Payment], Webhook]


class Sender:
    def __init__(self, behaviour: Behaviour, stats: Stats, store: Store) -> None:
        self._behaviour = behaviour
        self._stats = stats
        self._store = store
        self._session: aiohttp.ClientSession | None = None
        self._tasks: set[asyncio.Task[None]] = set()

    async def start(self) -> None:
        connector = aiohttp.TCPConnector(limit=256, keepalive_timeout=30)
        self._session = aiohttp.ClientSession(connector=connector, timeout=aiohttp.ClientTimeout(total=30))

    async def stop(self) -> None:
        for task in list(self._tasks):
            task.cancel()
        if self._session is not None:
            await self._session.close()

    def pending(self) -> int:
        return len(self._tasks)

    def run_flow(self, payment: Payment, statuses: list[Any], webhook_of: WebhookOf) -> None:
        """Sends one webhook per status, in order, in the background; the caller answers billing first."""
        task = asyncio.get_running_loop().create_task(self._flow(payment, statuses, webhook_of))
        self._tasks.add(task)
        task.add_done_callback(self._tasks.discard)

    async def _flow(self, payment: Payment, statuses: list[Any], webhook_of: WebhookOf) -> None:
        behaviour = self._behaviour
        try:
            await asyncio.sleep(self._delay(behaviour.webhook_delay_ms))
            for index, status in enumerate(statuses):
                if index > 0:
                    await asyncio.sleep(self._delay(behaviour.step_delay_ms))
                payment.status = status
                await self._send(payment, status, webhook_of(payment))
            self._store.finish(payment)
            if statuses and sent_twice(payment.reference, behaviour.duplicate_percent):
                await asyncio.sleep(self._delay(behaviour.step_delay_ms))
                await self._send(payment, statuses[-1], webhook_of(payment), repeat=True)
        except asyncio.CancelledError:
            raise
        except Exception:  # one payment's bug never stops the others
            log.exception("%s %s %s: the flow failed", payment.psp, payment.kind, payment.reference)

    def _delay(self, ms: int) -> float:
        return (ms + random.uniform(0, self._behaviour.webhook_jitter_ms)) / 1000.0

    async def _send(self, payment: Payment, status: Any, webhook: Webhook, repeat: bool = False) -> None:
        assert self._session is not None
        retry = self._behaviour.retry
        backoff_ms = retry.first_backoff_ms
        label = f"{status} (repeat)" if repeat else str(status)
        for attempt in range(1, retry.attempts + 1):
            started = time.perf_counter()
            try:
                async with self._session.request(
                    webhook.method, webhook.url, data=webhook.body, headers=webhook.headers
                ) as answer:
                    text = await answer.text()
                    code = answer.status
            except (aiohttp.ClientError, asyncio.TimeoutError) as error:
                code, text = 0, repr(error)
            ms = (time.perf_counter() - started) * 1000.0
            if code < 500 and code != 0:
                self._stats.webhook(payment.psp, payment.kind, label, code, ms)
                if code >= 400 and not repeat:
                    log.warning("%s %s %s %s: billing answered %d %s", payment.psp, payment.kind,
                                payment.reference, label, code, text[:300])
                return
            self._stats.retries[f"{payment.psp} {payment.kind} {code}"] += 1
            if attempt == 1 or attempt == retry.attempts:
                log.warning("%s %s %s %s: attempt %d answered %d %s", payment.psp, payment.kind,
                            payment.reference, label, attempt, code, text[:300])
            await asyncio.sleep(backoff_ms / 1000.0)
            backoff_ms = min(backoff_ms * 2, retry.max_backoff_ms)
        self._stats.webhook_failures[f"{payment.psp} {payment.kind} {label}"] += 1
