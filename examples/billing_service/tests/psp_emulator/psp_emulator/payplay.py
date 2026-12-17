"""Payplay (PspId 16): crypto top-ups in USD, payouts in USDT (TRC20).

Billing:  POST {base_url}/private-api/crypto-topups/{slug}  authorization: Bearer <api_key>
          {amount: "10.10", currency: "USD", external_order_id: <uuid>, …}  →  200 {order: {acquiring_url, order_number}}
          POST {base_url}/private-api/{slug}/withdrawal  {amount: "20.00", currency: "USDT", external_id: <uuid>,
          network, wallet}  →  200 {transactions: [{id}]}
Payplay:  POST <billing callbacks>/payplay/deposit_webhook and /payplay/withdrawal_webhook (Payplay is told no
          URL: the merchant configures it), `signature: <HMAC-SHA256 hex>` with deposit_webhook_api_key /
          withdrawal_webhook_api_key over the compact body, '/' as '\\/'. Every amount is a string.
Flows:    deposit INIT → OPEN → COMPLETE, credited with external_currencies' USD amount (the top-up total);
          a declined deposit gets DECLINED, which billing refuses (400: a top-up has no decline in billing's
          port), so it stays open, as an abandoned top-up does. Payout PENDING_WITHDRAWAL → COMPLETE | DECLINED.
"""

from __future__ import annotations

import uuid
from typing import Any

from aiohttp import web

from .context import Context
from .outcome import Outcome
from .signing import payplay_body, payplay_signature
from .store import Payment
from .webhooks import Webhook

PSP = "payplay"


def routes(context: Context) -> list[web.RouteDef]:
    settings = context.settings.psps.get(PSP)
    intermediate = context.settings.behaviour.intermediate(PSP)

    def refused(request: web.Request, call: str) -> web.Response | None:
        if settings is None:
            return context.refuse(PSP, call, 503, "Payplay is not configured in the PSP emulator")
        if request.headers.get("authorization") != f"Bearer {settings['api_key']}":
            return context.refuse(PSP, call, 401, "bad api key")
        if request.match_info["slug"] != settings["slug"]:
            return context.refuse(PSP, call, 404, "unknown merchant")
        return None

    async def topup(request: web.Request) -> web.Response:
        if (refusal := refused(request, "crypto-topups")) is not None:
            return refusal
        body: dict[str, Any] = await request.json()
        reference = body.get("external_order_id", "")
        if not reference or not body.get("amount"):
            return context.refuse(PSP, "crypto-topups", 422, "amount and external_order_id are required")

        order = str(uuid.uuid4())
        outcome = context.outcome(reference)
        payment = Payment(psp=PSP, kind="deposit", id=order, reference=reference, request=body, extra={"tx": str(uuid.uuid4())})
        context.store.add(payment)
        final = "COMPLETE" if outcome is Outcome.APPROVED else "DECLINED"
        context.sender.run_flow(payment, ["INIT", "OPEN", final] if intermediate else [final], deposit_webhook)
        return context.answer(PSP, "crypto-topups", {"order": {"acquiring_url": context.pay_url(PSP, order, outcome), "order_number": order}})

    async def withdrawal(request: web.Request) -> web.Response:
        if (refusal := refused(request, "withdrawal")) is not None:
            return refusal
        body: dict[str, Any] = await request.json()
        reference = body.get("external_id", "")
        if not reference or not body.get("amount"):
            return context.refuse(PSP, "withdrawal", 422, "amount and external_id are required")

        transaction = str(uuid.uuid4())
        payment = Payment(psp=PSP, kind="withdrawal", id=transaction, reference=reference, request=body)
        context.store.add(payment)
        final = "COMPLETE" if context.outcome(reference) is Outcome.APPROVED else "DECLINED"
        context.sender.run_flow(payment, ["PENDING_WITHDRAWAL", final] if intermediate else [final], withdrawal_webhook)
        return context.answer(PSP, "withdrawal", {"transactions": [{"id": transaction}]})

    def signed(payload: dict[str, Any], key: str, path: str) -> Webhook:
        headers = {"content-type": "application/json", "signature": payplay_signature(key, payload)}
        return Webhook("POST", f"{context.settings.billing_callbacks}{path}", payplay_body(payload), headers)

    def deposit_webhook(payment: Payment) -> Webhook:
        amount = payment.request["amount"]
        payload = {
            "transaction": {
                "id": payment.extra["tx"],
                "order_id": payment.id,
                "external_order_id": payment.reference,
                "currency": "USDT",
                "value": amount,
                "type": "DEPOSIT",
                "status": payment.status,
                "external_currencies": [{"currency": payment.request.get("currency", "USD"), "amount": amount}],
            },
            "event_type": "transaction::was_final_exchange" if payment.status == "COMPLETE" else "transaction::status_changed",
        }
        return signed(payload, settings["deposit_webhook_api_key"], "/payplay/deposit_webhook")

    def withdrawal_webhook(payment: Payment) -> Webhook:
        payload = {
            "transaction": {
                "id": payment.id,
                "external_id": payment.reference,
                "order": payment.id,
                "currency": payment.request.get("currency", "USDT"),
                "value": payment.request["amount"],
                "type": "WITHDRAWAL",
                "status": payment.status,
            },
            "event_type": "transaction::status_changed",
        }
        return signed(payload, settings["withdrawal_webhook_api_key"], "/payplay/withdrawal_webhook")

    return [
        web.post("/payplay/private-api/crypto-topups/{slug}", topup),
        web.post("/payplay/private-api/{slug}/withdrawal", withdrawal),
    ]
