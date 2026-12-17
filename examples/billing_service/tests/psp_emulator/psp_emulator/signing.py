"""The providers' signatures, as billing checks them (each function names billing's code that checks it;
tests/test_signing.py runs them on billing's own test vectors)."""

from __future__ import annotations

import base64
import hashlib
import hmac
import json
from typing import Any

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec


def p2pay_signature(private_key_pem: str, data: str) -> str:
    """P2Pay: ECDSA over SHA-256 of the `data` string's bytes, DER, base64 (psps/p2pay/P2PaySignature.cpp)."""
    key = serialization.load_pem_private_key(private_key_pem.encode("ascii"), password=None)
    if not isinstance(key, ec.EllipticCurvePrivateKey):
        raise ValueError("P2Pay's key must be an EC key")
    return base64.b64encode(key.sign(data.encode("utf-8"), ec.ECDSA(hashes.SHA256()))).decode("ascii")


def p2pay_verifies(public_key_pem: str, data: str, signature: str) -> bool:
    key = serialization.load_pem_public_key(public_key_pem.encode("ascii"))
    if not isinstance(key, ec.EllipticCurvePublicKey):
        return False
    try:
        key.verify(base64.b64decode(signature), data.encode("utf-8"), ec.ECDSA(hashes.SHA256()))
        return True
    except Exception:
        return False


def payplay_body(payload: dict[str, Any]) -> bytes:
    """The bytes Payplay sends: compact JSON, keys in order, UTF-8 as is."""
    return json.dumps(payload, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def payplay_signature(key: str, payload: dict[str, Any]) -> str:
    """Payplay: HMAC-SHA256, lower hex, over the body re-serialised compactly with every '/' written '\\/'
    (psps/payplay/PayplaySignature.cpp: billing signs its own nlohmann dump of the parsed body). Amounts
    travel as strings, so no number is printed differently on either side."""
    text = json.dumps(payload, separators=(",", ":"), ensure_ascii=False).replace("/", "\\/")
    return hmac.new(key.encode("utf-8"), text.encode("utf-8"), hashlib.sha256).hexdigest()


def payplace_signature(private_api_key: str, raw_body: bytes) -> str:
    """Payplace: base64 of the raw SHA-1 of key + body + key, over the exact bytes sent
    (psps/payplace/PayplaceSignature.cpp)."""
    key = private_api_key.encode("utf-8")
    return base64.b64encode(hashlib.sha1(key + raw_body + key).digest()).decode("ascii")


def fourbill_auth_hash(point_id: int, secret_key: str, key: int) -> str:
    """FourBill: lower-hex MD5 of point id, secret and the key (unix seconds), as decimal text with no
    separators (psps/fourbill/FourBillAuthentication.cpp). Billing signs its calls; the PSP emulator checks."""
    return hashlib.md5(f"{point_id}{secret_key}{key}".encode("utf-8")).hexdigest()


def basic_credentials(header: str | None) -> tuple[str, str] | None:
    """Payplace's `authorization: Basic base64(account_id:auth_api_key)`."""
    if not header or not header.startswith("Basic "):
        return None
    try:
        user, _, password = base64.b64decode(header[6:]).decode("utf-8").partition(":")
    except Exception:
        return None
    return user, password
