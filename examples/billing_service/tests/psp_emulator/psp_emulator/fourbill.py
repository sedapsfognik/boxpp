"""FourBill: Pix (PspId 13, BRL) and Mercado Pago (PspId 17, ARS), deposits and payouts.

Billing:  POST {base_url}/transaction/create | /transaction/pay | /transaction/find, every body carrying
          `auth: {key: unix seconds, point: <point_id>, hash: md5(point_id + secret_key + key)}`, the method
          (pix or mercado_pago) found by its point. create → {response: {result: {id, pay_url}}};
          pay → {response: {id}}; find {external_transaction_id} → {response: {id, status, amount,
          amount_currency, fields}}. An `error` with a code other than 0 is a refusal.
FourBill: GET {point.callback_url} (billing's /fourbill/{deposit,withdrawal}_webhook/<uuid>), no body and no
          signature: billing calls /transaction/find and trusts only its answer.
Statuses: 10 pending → 1 success | 3 cancelled (deposit) | 2 failed (payout). find echoes the amount billing
          sent (fee included) and the payer `fields` it sent, which billing requires back.
"""

from __future__ import annotations

import itertools
import time
from typing import Any

from aiohttp import web

from .context import Context
from .outcome import Outcome
from .signing import fourbill_auth_hash
from .store import Payment
from .webhooks import Webhook

PSP = "fourbill"
PENDING, SUCCESS, FAILED, CANCELLED = 10, 1, 2, 3
AUTH_WINDOW_S = 300

_ids = itertools.count(int(time.time()) * 1000)


def routes(context: Context) -> list[web.RouteDef]:
    settings = context.settings.psps.get(PSP)
    intermediate = context.settings.behaviour.intermediate(PSP)

    def auth_error(body: dict[str, Any]) -> str | None:
        """FourBill refuses a call whose auth doesn't hold: the method by its point, the hash, a fresh key."""
        auth = body.get("auth") or {}
        methods = [settings.get("pix"), settings.get("mercado_pago")]
        method = next((m for m in methods if m and m.get("point_id") == auth.get("point")), None)
        if method is None:
            return "unknown point"
        key = auth.get("key")
        if not isinstance(key, int) or abs(time.time() - key) > AUTH_WINDOW_S:
            return "stale key"
        if auth.get("hash") != fourbill_auth_hash(method["point_id"], method["secret_key"], key):
            return "bad hash"
        return None

    def error(call: str, code: int, message: str) -> web.Response:
        return context.answer(PSP, call, {"error": {"code": code, "message": message}})

    async def checked(request: web.Request, call: str) -> dict[str, Any] | web.Response:
        if settings is None:
            return context.refuse(PSP, call, 503, "FourBill is not configured in the PSP emulator")
        body: dict[str, Any] = await request.json()
        if (problem := auth_error(body)) is not None:
            return error(call, 401, problem)
        return body

    async def create(request: web.Request) -> web.Response:
        body = await checked(request, "create")
        if isinstance(body, web.Response):
            return body
        reference = body.get("external_transaction_id", "")
        callback = (body.get("point") or {}).get("callback_url", "")
        if not reference or not callback or not isinstance(body.get("amount"), int):
            return error("create", 422, "external_transaction_id, amount and point.callback_url are required")

        payment = Payment(psp=PSP, kind="deposit", id=str(next(_ids)), reference=reference, request=body, status=PENDING)
        context.store.add(payment)
        outcome = context.outcome(reference)
        final = SUCCESS if outcome is Outcome.APPROVED else CANCELLED
        context.sender.run_flow(payment, [PENDING, final] if intermediate else [final], nudge)
        return context.answer(PSP, "create", {"response": {"result": {"id": int(payment.id), "pay_url": context.pay_url(PSP, payment.id, outcome)}}})

    async def pay(request: web.Request) -> web.Response:
        body = await checked(request, "pay")
        if isinstance(body, web.Response):
            return body
        reference = body.get("external_transaction_id", "")
        callback = (body.get("point") or {}).get("callback_url", "")
        if not reference or not callback or not isinstance(body.get("amount"), int):
            return error("pay", 422, "external_transaction_id, amount and point.callback_url are required")

        payment = Payment(psp=PSP, kind="withdrawal", id=str(next(_ids)), reference=reference, request=body, status=PENDING)
        context.store.add(payment)
        final = SUCCESS if context.outcome(reference) is Outcome.APPROVED else FAILED
        context.sender.run_flow(payment, [PENDING, final] if intermediate else [final], nudge)
        return context.answer(PSP, "pay", {"response": {"id": int(payment.id)}})

    async def find(request: web.Request) -> web.Response:
        body = await checked(request, "find")
        if isinstance(body, web.Response):
            return body
        payment = context.store.by_reference(PSP, body.get("external_transaction_id", ""))
        if payment is None:
            return error("find", 404, "transaction not found")
        sent = payment.request
        return context.answer(PSP, "find", {"response": {
            "id": int(payment.id),
            "status": payment.status,
            "amount": sent["amount"],
            "amount_currency": sent.get("amount_currency", ""),
            "fields": sent.get("fields", {}),
        }})

    def nudge(payment: Payment) -> Webhook:
        return Webhook("GET", payment.request["point"]["callback_url"], None, {})

    return [
        web.post("/fourbill/transaction/create", create),
        web.post("/fourbill/transaction/pay", pay),
        web.post("/fourbill/transaction/find", find),
    ]
