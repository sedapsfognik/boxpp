"""The PSP emulator's signatures against billing's own test vectors (examples/billing_service/tests/*Test.cpp),
so a webhook the PSP emulator signs is one billing accepts."""

import json
import unittest

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec

from psp_emulator.payplace import ukrainian_iban
from psp_emulator.signing import (
    fourbill_auth_hash,
    p2pay_signature,
    p2pay_verifies,
    payplace_signature,
    payplay_signature,
)


class FourBill(unittest.TestCase):
    def test_vectors(self):  # FourBillTest.cpp, AuthHashIsLowerHexMd5OfPointSecretAndKey
        self.assertEqual(fourbill_auth_hash(12345, "s3cr3t", 1700000000), "94b838d0584962da468f0a55781a332d")
        self.assertEqual(fourbill_auth_hash(70, "secret_key_example", 1734186000), "e4098f7ae80da78433892459d649409e")


class Payplace(unittest.TestCase):
    def test_key_body_key(self):  # PayplaceTest.cpp, KeyBodyKey
        self.assertEqual(payplace_signature("k", b'{"a":1}'), "nYK7j8yDMUrrDLPrCyRsEzp7HOg=")

    def test_iban_is_valid(self):
        iban = ukrainian_iban("1937478243167")
        self.assertEqual(len(iban), 29)
        moved = iban[4:] + "3010" + iban[2:4]
        self.assertEqual(int(moved) % 97, 1)
        self.assertEqual(iban, "UA423223130000001937478243167")  # billing.js ukrainianIban, the same player


class Payplay(unittest.TestCase):
    def test_todays_vector(self):  # PayplayTest.cpp, SignatureMatchesTodaysVector
        body = json.loads(VECTOR_BODY)
        key = "5c01a80f1c5d3a444f5d454d1c35a1ad4641dd0d0ae08241856fff165d99d8c2"
        self.assertEqual(payplay_signature(key, body), "fd2cce11eda95d22c1ed799082a9e5bec8223d64554c84e3e1ac54ba9c6c9fed")


class P2Pay(unittest.TestCase):
    def test_billings_vector_verifies(self):  # P2PayTest.cpp: a P-192 key, openssl dgst -sha256 -sign
        public = ("-----BEGIN PUBLIC KEY-----\n"
                  "MEkwEwYHKoZIzj0CAQYIKoZIzj0DAQEDMgAEbw2hOvkrzzpAPHRbjKi/TPo4AZ2t\n"
                  "Dw0OsgvWAhoTh7lVmoYdXaidbJbuk8BKma29\n"
                  "-----END PUBLIC KEY-----\n")
        data = '{"searchRequestId":"0b6f1c3e-5a52-4d2b-9a3e-2f1d6c7b8a90","status":"DONE"}'
        signature = "MDUCGQDazVKeJ6yrsAwEsJU6YHROFHwRhCZ42YgCGF5EAafK0YylcGp7lv/tsW4RefZmAdfIKA=="
        self.assertTrue(p2pay_verifies(public, data, signature))
        self.assertFalse(p2pay_verifies(public, data.replace("DONE", "FAIL"), signature))

    def test_signs_what_billing_verifies(self):
        key = ec.generate_private_key(ec.SECP256R1())
        private = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8,
                                    serialization.NoEncryption()).decode()
        public = key.public_key().public_bytes(serialization.Encoding.PEM,
                                               serialization.PublicFormat.SubjectPublicKeyInfo).decode()
        data = '{"searchRequestId":"x","status":"DONE"}'
        self.assertTrue(p2pay_verifies(public, data, p2pay_signature(private, data)))


# PayplayTest.cpp's vectorBody(), the keys in the order received.
VECTOR_BODY = """{"transaction":{"id":"a04f8eeb-2c77-44e5-a1a5-14be6151b95b","order_id":"03a732bc-b80c-4a8a-b8da-2b8a3b02436d",
"external_order_id":"84f05afd-3ac0-4b3b-9341-0c33057a286f","currency":"USDT","visible_ticker":null,"value":"10",
"is_internal":true,"type":"DEPOSIT","status":"COMPLETE","hash":"internal_transaction_254e6813-f5ae-42c3-96b3-f8dd00b89e45",
"created_at":"2025-11-08 21:00:06","completed_at":"2025-11-08 21:00:06","fee_amount":"0.09","merchant_fee_amount":null,
"fee_currency":"USDT","fee_currency_visible_ticker":null,"is_min_fee_applied":false,"decline_reason":null,"stock_orders":[],
"received_after_conversion":null,"received_amount":null,"received_currency":"USDT","external_currencies":[],
"received_total":"9.91","transaction_received_total":"9.910000","external_id":null,"comment":null},
"event_type":"transaction::was_final_exchange"}"""


if __name__ == "__main__":
    unittest.main()
