"""What billing needs from the platform besides the providers, faked here too:

- account_service's private API (protocol/spec/clients/AccountServiceApi.yaml; the endpoints don't exist in
  account_service yet, billing's HANDOVER D6): every player exists, has KYC (Payplace checks it), a Ukrainian
  traffic country, no bonus, and every limit allows the whole amount;
- the exchange-rate API (ExchangeRateApi.yaml): fixed rates from the settings (BRL and ARS have no fixed
  rate in billing, so FourBill needs it);
- account_service's side of billing's events: a queue bound to billing's exchange, which it declares (billing
  publishes but declares nothing), counted by event.
"""

from __future__ import annotations

import asyncio
import json
import logging
from typing import Any

from aiohttp import web

from .context import Context

log = logging.getLogger("psp_emulator.fake_platform")
UKRAINE = 233


def profile_of(player_id: int) -> dict[str, Any]:
    tax_id = str(player_id % 10**10).zfill(10)
    return {
        "player_id": player_id,
        "email": f"player{player_id}@load.test",
        "language": "en",
        "traffic_country_id": UKRAINE,
        "has_deposit_limit": True,
        "deposit_limit_remaining": 10**12,
        "is_bonus_player": False,
        "first_name": "Load",
        "second_name": f"Player{player_id}",
        "date_of_birth": "1990-01-01",
        "phone": "+380" + str(player_id % 10**9).zfill(9),
        "registration_country_code": "UA",
        "traffic_country_code": "UA",
        "kyc": {
            "full_name": f"Load Player{player_id}",
            "first_name": "Load",
            "last_name": f"Player{player_id}",
            "document_id": tax_id,
            "tax_id": tax_id,
            "birth_date": "1990-01-01",
            "country": "UA",
            "raw": {},
        },
    }


def routes(context: Context) -> list[web.RouteDef]:
    settings = context.settings

    def unauthorized(request: web.Request, call: str) -> web.Response | None:
        if request.headers.get("x-auth-token") != settings.account_service_api_key:
            return context.refuse("account_service", call, 401, "bad x-auth-token")
        return None

    def player(request: web.Request, call: str) -> int | web.Response:
        try:
            return int(request.match_info["player_id"])
        except ValueError:
            return context.refuse("account_service", call, 404, "no such player")

    async def profile(request: web.Request) -> web.Response:
        if (refusal := unauthorized(request, "profile")) is not None:
            return refusal
        player_id = player(request, "profile")
        if isinstance(player_id, web.Response):
            return player_id
        return context.answer("account_service", "profile", profile_of(player_id))

    async def limits(request: web.Request) -> web.Response:
        if (refusal := unauthorized(request, "limits")) is not None:
            return refusal
        body: dict[str, Any] = await request.json()
        allowed = int((body.get("funds") or {}).get("amount", 0))
        return context.answer("account_service", "limits", {"result": 1, "allowed": allowed})

    async def latest(request: web.Request) -> web.Response:
        if request.query.get("access_key") != settings.exchange_rates_api_key:
            return context.refuse("exchange_rates", "latest", 401, "bad access_key")
        base = request.query.get("base", "USD")
        symbols = [s for s in request.query.get("symbols", "").split(",") if s]
        if base not in settings.rates or any(s not in settings.rates for s in symbols):
            return context.answer("exchange_rates", "latest", {"success": False, "error": {"code": 202, "type": "invalid_currency_codes"}})
        rates = {s: settings.rates[s] / settings.rates[base] for s in symbols}
        return context.answer("exchange_rates", "latest", {"success": True, "base": base, "rates": rates})

    return [
        web.get("/account/private/billing/players/{player_id}/profile", profile),
        web.post("/account/private/billing/players/{player_id}/limits/check", limits),
        web.get("/exchange/v1/latest", latest),
    ]


async def consume_events(context: Context) -> None:
    """account_service's queue on billing's exchange, counted by routing key and event; reconnects forever."""
    events = context.settings.events
    if events is None:
        return
    import aio_pika  # only when events are configured

    while True:
        try:
            connection = await aio_pika.connect_robust(events.url)
            async with connection:
                channel = await connection.channel()
                await channel.set_qos(prefetch_count=500)
                exchange = await channel.declare_exchange(events.exchange, aio_pika.ExchangeType.TOPIC, durable=True)
                queue = await channel.declare_queue(events.queue, durable=True)
                await queue.bind(exchange, routing_key="#")
                log.info("consuming billing's events from %s on exchange %s", events.queue, events.exchange)
                async with queue.iterator() as messages:
                    async for message in messages:
                        async with message.process():
                            try:
                                event = json.loads(message.body).get("event", "?")
                            except (ValueError, AttributeError):
                                event = "unreadable"
                            context.stats.events[f"{message.routing_key} {event}"] += 1
        except asyncio.CancelledError:
            raise
        except Exception as error:
            log.warning("billing's events: %r; reconnecting in 5 s", error)
            await asyncio.sleep(5)
