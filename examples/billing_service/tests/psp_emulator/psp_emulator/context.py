"""What every fake provider's handlers share."""

from __future__ import annotations

from dataclasses import dataclass
from urllib.parse import quote

from aiohttp import web

from .config import Settings
from .outcome import Outcome, outcome_of
from .stats import Stats
from .store import Store
from .webhooks import Sender


@dataclass(frozen=True)
class Context:
    settings: Settings
    store: Store
    sender: Sender
    stats: Stats

    def outcome(self, payment_id: str) -> Outcome:
        return outcome_of(payment_id, self.settings.behaviour.decline_percent)

    def pay_url(self, psp: str, payment_id: str, outcome: Outcome) -> str:
        """The player's payment page. It does nothing (the PSP emulator completes payments by itself); its
        `outcome` tells the load test how the deposit will end."""
        return f"{self.settings.public_url}/pay/{psp}/{quote(payment_id)}?outcome={outcome.value}"

    def answer(self, psp: str, call: str, body: object, status: int = 200) -> web.Response:
        self.stats.call(psp, call, status)
        return web.json_response(body, status=status)

    def refuse(self, psp: str, call: str, status: int, message: str) -> web.Response:
        self.stats.call(psp, call, status)
        return web.json_response({"error": message}, status=status)
