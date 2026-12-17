"""Payplace: IBAN (PspId 18) and Apple/Google Pay (PspId 20) deposits, IBAN payouts; UAH.

Billing:  POST {base_url}/payment-invoices (payin account) and /payout-invoices (payout account), JSON:API
          bodies, `authorization: Basic base64(account_id:auth_api_key)`; both answer 201 {data: {id, type,
          attributes}}; a payment invoice's attributes carry hpp_url, the player's link.
Payplace: POST {attributes.callback_url} (billing's /payplace/{deposit,withdrawal}_webhook) with the invoice as
          JSON:API, `x-signature: base64(sha1(private_api_key + raw body + private_api_key))`, the key the
          account's whose service is in data.relationships.payment-service / payout-service. Amounts are
          numbers in major units (billing truncates to whole units: the load test sends whole-UAH amounts).
Checks:   on `processed` billing compares included[0] (the customer, echoed from the invoice) with the KYC
          the fake account_service gave, and for IBAN the sender's tax id (sender_identifycode) too.
Flows:    deposit process_pending → processed | process_failed; payout process_pending → processed |
          process_failed. Payplace Card (PspId 19: archived; its holds are a chron poll of GET invoice,
          capture and void) is not emulated.
"""

from __future__ import annotations

import json
import secrets
from typing import Any

from aiohttp import web

from .context import Context
from .outcome import Outcome
from .signing import basic_credentials, payplace_signature
from .store import Payment
from .webhooks import Webhook

PSP = "payplace"
IBAN_INVOICE, IBAN_PAYOUT = "mtb_uah_invoice", "mtb_uah"
WALLET_INVOICES = ("applepay_uah_hpp", "googlepay_uah_hpp")


def ukrainian_iban(player_id: str) -> str:
    """The player's bank account, a valid UA IBAN (mod 97): UA, check digits, a bank code, the player's id in
    19 digits. Billing saves a deposit's sender IBAN and pays an IBAN payout only to it, so the load test
    (billing.js, ukrainianIban) asks for a payout to the same account."""
    bban = "322313" + "".join(ch for ch in player_id if ch.isdigit()).rjust(19, "0")[-19:]
    check = 98 - int(bban + "3010" + "00") % 97  # U = 30, A = 10
    return f"UA{check:02d}{bban}"


def routes(context: Context) -> list[web.RouteDef]:
    settings = context.settings.psps.get(PSP)
    intermediate = context.settings.behaviour.intermediate(PSP)

    def account(service: str, direction: str) -> dict[str, Any] | None:
        """The commerce account (credentials and signing key) of a service: IBAN's for the mtb services,
        the card account's for the card and wallet ones."""
        if settings is None:
            return None
        variant = "iban" if service in (IBAN_INVOICE, IBAN_PAYOUT) else "card"
        return (settings.get(variant) or {}).get(direction)

    def unauthorized(request: web.Request, credentials: dict[str, Any] | None) -> bool:
        given = basic_credentials(request.headers.get("authorization"))
        return credentials is None or given != (credentials["account_id"], credentials["auth_api_key"])

    def errors(call: str, status: int, detail: str) -> web.Response:
        context.stats.call(PSP, call, status)
        return web.json_response({"errors": [{"status": str(status), "detail": detail}]}, status=status)

    async def payment_invoice(request: web.Request) -> web.Response:
        body: dict[str, Any] = await request.json()
        attributes = (body.get("data") or {}).get("attributes") or {}
        service = attributes.get("service", "")
        if service not in (IBAN_INVOICE, *WALLET_INVOICES):
            return errors("payment-invoices", 422, f"service {service!r} is not emulated")
        if unauthorized(request, account(service, "payin")):
            return errors("payment-invoices", 401, "bad credentials")
        if not attributes.get("reference_id") or not attributes.get("callback_url") or not attributes.get("amount"):
            return errors("payment-invoices", 422, "reference_id, callback_url and amount are required")

        invoice = f"cpi_{secrets.token_hex(8)}"
        payment = Payment(psp=PSP, kind="deposit", id=invoice, reference=attributes["reference_id"], request=attributes, status="created")
        context.store.add(payment)
        outcome = context.outcome(payment.reference)
        final = "processed" if outcome is Outcome.APPROVED else "process_failed"
        context.sender.run_flow(payment, ["process_pending", final] if intermediate else [final], deposit_webhook)
        return context.answer(PSP, "payment-invoices", {"data": {
            "id": invoice,
            "type": "payment-invoices",
            "attributes": {**invoice_attributes(payment), "hpp_url": context.pay_url(PSP, invoice, outcome)},
        }, "included": []}, status=201)

    async def payout_invoice(request: web.Request) -> web.Response:
        body: dict[str, Any] = await request.json()
        attributes = (body.get("data") or {}).get("attributes") or {}
        service = attributes.get("service", "")
        if service != IBAN_PAYOUT:
            return errors("payout-invoices", 422, f"service {service!r} is not emulated")
        if unauthorized(request, account(service, "payout")):
            return errors("payout-invoices", 401, "bad credentials")
        if not attributes.get("reference_id") or not attributes.get("callback_url") or not attributes.get("amount"):
            return errors("payout-invoices", 422, "reference_id, callback_url and amount are required")

        invoice = f"cpoi_{secrets.token_hex(8)}"
        payment = Payment(psp=PSP, kind="withdrawal", id=invoice, reference=attributes["reference_id"], request=attributes, status="created")
        context.store.add(payment)
        final = "processed" if context.outcome(payment.reference) is Outcome.APPROVED else "process_failed"
        context.sender.run_flow(payment, ["process_pending", final] if intermediate else [final], withdrawal_webhook)
        return context.answer(PSP, "payout-invoices", {"data": {"id": invoice, "type": "payout-invoices", "attributes": invoice_attributes(payment)}}, status=201)

    def major(amount: str) -> int | float:
        value = float(amount)
        return int(value) if value.is_integer() else value

    def invoice_attributes(payment: Payment) -> dict[str, Any]:
        sent = payment.request
        amount = major(sent["amount"])
        done = payment.status == "processed"
        return {
            "status": payment.status,
            "resolution": "ok" if payment.status != "process_failed" else "declined",
            "failure_reason": None if payment.status != "process_failed" else "declined_by_psp_emulator",
            "reference_id": payment.reference,
            "amount": amount,
            "processed_amount": amount if done else None,
            "currency": sent.get("currency", "UAH"),
            "fee": 0,
            "test_mode": bool(sent.get("test_mode", False)),
            "metadata": sent.get("metadata", {}),
            "fields": sent.get("fields", {}),
            "payouts": [],
        }

    def customer(payment: Payment) -> dict[str, Any]:
        sent = payment.request.get("customer") or {}
        return {"type": "customers", "id": f"cus_{payment.reference[:8]}", "attributes": {
            "reference_id": sent.get("reference_id"),
            "name": sent.get("name"),
            "individual_tax_id": sent.get("individual_tax_id"),
        }}

    def signed(payment: Payment, document: dict[str, Any], key: str) -> Webhook:
        raw = json.dumps(document, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
        headers = {"content-type": "application/json", "x-signature": payplace_signature(key, raw)}
        return Webhook("POST", payment.request["callback_url"], raw, headers)

    def deposit_webhook(payment: Payment) -> Webhook:
        service = payment.request["service"]
        tax_id = (payment.request.get("customer") or {}).get("individual_tax_id") or ""
        attributes = invoice_attributes(payment)
        if service == IBAN_INVOICE:
            attributes["payload"] = {
                "sender_iban": ukrainian_iban(str((payment.request.get("customer") or {}).get("reference_id", ""))),
                "sender_identifycode": tax_id,
                "sender_name": (payment.request.get("customer") or {}).get("name"),
                "platpurpose": f"Payment {payment.reference}",
            }
        else:
            attributes["payload"] = {"payment_card": {"mask": "512381******0000", "network": "mastercard"}}
            attributes["rrn"] = str(secrets.randbelow(10**12)).zfill(12)
            attributes["approval_code"] = secrets.token_hex(3).upper()
        document = {
            "data": {
                "id": payment.id,
                "type": "payment-invoices",
                "attributes": attributes,
                "relationships": {"payment-service": {"data": {"type": "payment-services", "id": service}}},
            },
            "included": [customer(payment)],
        }
        return signed(payment, document, account(service, "payin")["private_api_key"])

    def withdrawal_webhook(payment: Payment) -> Webhook:
        service = payment.request["service"]
        document = {
            "data": {
                "id": payment.id,
                "type": "payout-invoices",
                "attributes": invoice_attributes(payment),
                "relationships": {"payout-service": {"data": {"type": "payout-services", "id": service}}},
            },
            "included": [customer(payment)],
        }
        return signed(payment, document, account(service, "payout")["private_api_key"])

    return [
        web.post("/payplace/api/payment-invoices", payment_invoice),
        web.post("/payplace/api/payout-invoices", payout_invoice),
    ]
