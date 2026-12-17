"""The PSP emulator's HTTP server: every fake provider, account_service and the exchange-rate API on one port,
each under its own path prefix (billing's settings point each base URL there), plus

  GET /health                 200 once serving
  GET /stats                  the counters (stats.py) and how many payments and webhooks are in flight
  GET /pay/{psp}/{id}         the player's payment page: a placeholder (payments complete by themselves)
"""

from __future__ import annotations

import asyncio
import logging

from aiohttp import web

from . import fake_platform, fourbill, p2pay, payplace, payplay
from .config import Settings
from .context import Context
from .stats import Stats
from .store import Store
from .webhooks import Sender

log = logging.getLogger("psp_emulator")


def build(settings: Settings) -> web.Application:
    stats = Stats()
    store = Store(settings.behaviour.record_ttl_s)
    sender = Sender(settings.behaviour, stats, store)
    context = Context(settings=settings, store=store, sender=sender, stats=stats)
    background: list[asyncio.Task[None]] = []

    async def health(_: web.Request) -> web.Response:
        return web.json_response({"status": "ok"})

    async def stats_page(_: web.Request) -> web.Response:
        return web.json_response({**stats.as_json(), "payments_known": len(store), "flows_in_flight": sender.pending()})

    async def pay_page(request: web.Request) -> web.Response:
        return web.Response(text=f"{request.match_info['psp']} payment {request.match_info['id']}: the PSP emulator completes it by itself\n")

    async def on_startup(_: web.Application) -> None:
        await sender.start()
        loop = asyncio.get_running_loop()
        background.append(loop.create_task(store.expire_forever()))
        background.append(loop.create_task(fake_platform.consume_events(context)))
        configured = sorted(settings.psps)
        log.info("emulating %s on port %d; webhooks to %s", ", ".join(configured) or "no provider", settings.port, settings.billing_callbacks)

    async def on_cleanup(_: web.Application) -> None:
        for task in background:
            task.cancel()
        await sender.stop()

    app = web.Application(client_max_size=1024 * 1024)
    app.add_routes([
        web.get("/health", health),
        web.get("/stats", stats_page),
        web.get("/pay/{psp}/{id}", pay_page),
        *fake_platform.routes(context),
        *p2pay.routes(context),
        *payplay.routes(context),
        *fourbill.routes(context),
        *payplace.routes(context),
    ])
    app.on_startup.append(on_startup)
    app.on_cleanup.append(on_cleanup)
    return app
