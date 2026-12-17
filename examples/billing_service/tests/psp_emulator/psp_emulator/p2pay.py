"""P2Pay (PspId 9): deposits only, UAH.

Billing:  POST {deposit_api_address}/api/search-requests  {merchantId, internalClientId, amount (whole UAH),
          webhookUrl, …}  →  200 {id, paymentUrl}   (no auth: merchantId is the credential)
P2Pay:    POST {webhookUrl}  {"data": "<JSON text: searchRequestId, status>", "signature": base64(DER ECDSA
          P-256/SHA-256 of the data text)}; billing finds the payment by searchRequestId.
Flow:     AWAIT_FIAT_SENT → AWAIT_FIAT_RECEIVED → DONE (declined: CANCELED; billing declines any status it
          doesn't know). Billing never sends its uuid to P2Pay, so the outcome is keyed by P2Pay's id.
"""

from __future__ import annotations

import json
import uuid
from typing import Any

from aiohttp import web

from .context import Context
from .outcome import Outcome
from .signing import p2pay_signature
from .store import Payment
from .webhooks import Webhook

PSP = "p2pay"


def routes(context: Context) -> list[web.RouteDef]:
    settings = context.settings.psps.get(PSP)

    async def search_request(request: web.Request) -> web.Response:
        if settings is None:
            return context.refuse(PSP, "search-requests", 503, "P2Pay is not configured in the PSP emulator")
        body: dict[str, Any] = await request.json()
        if body.get("merchantId") != settings["merchant_id"]:
            return context.refuse(PSP, "search-requests", 403, "unknown merchantId")
        if not isinstance(body.get("amount"), int) or body["amount"] <= 0 or not body.get("webhookUrl"):
            return context.refuse(PSP, "search-requests", 400, "amount and webhookUrl are required")

        search_id = str(uuid.uuid4())
        outcome = context.outcome(search_id)
        payment = Payment(psp=PSP, kind="deposit", id=search_id, reference=search_id, request=body)
        context.store.add(payment)

        final = "DONE" if outcome is Outcome.APPROVED else "CANCELED"
        steps = ["AWAIT_FIAT_SENT", "AWAIT_FIAT_RECEIVED", final] if context.settings.behaviour.intermediate(PSP) else [final]
        context.sender.run_flow(payment, steps, webhook)
        # Billing appends "&lang=…", so the link already has a query.
        return context.answer(PSP, "search-requests", {"id": search_id, "paymentUrl": context.pay_url(PSP, search_id, outcome)})

    def webhook(payment: Payment) -> Webhook:
        data = json.dumps({"searchRequestId": payment.id, "status": payment.status}, separators=(",", ":"))
        body = json.dumps({"data": data, "signature": p2pay_signature(context.settings.p2pay_private_key, data)})
        return Webhook("POST", payment.request["webhookUrl"], body.encode("utf-8"), {"content-type": "application/json"})

    return [web.post("/p2pay/api/search-requests", search_request)]
