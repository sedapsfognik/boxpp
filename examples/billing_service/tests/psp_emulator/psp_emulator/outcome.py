"""What happens to a payment, decided from its id alone, so the load test can predict it.

The id is billing's transaction uuid (every provider but P2Pay gets it) or, for P2Pay, the uuid billing
sent nowhere: P2Pay's own search request id, which the PSP emulator makes from the player and amount. The
same rule is in the load test (tests/load/billing.js, `outcomeOf`): md5 of the id, its first 8 hex
digits as a number, modulo 100.
"""

from __future__ import annotations

import hashlib
from enum import Enum


class Outcome(Enum):
    APPROVED = "approved"
    DECLINED = "declined"


def bucket(payment_id: str, salt: str = "") -> int:
    digest = hashlib.md5((salt + payment_id).encode("utf-8")).hexdigest()
    return int(digest[:8], 16) % 100


def outcome_of(payment_id: str, decline_percent: int) -> Outcome:
    return Outcome.DECLINED if bucket(payment_id) < decline_percent else Outcome.APPROVED


def sent_twice(payment_id: str, duplicate_percent: int) -> bool:
    return bucket(payment_id, "duplicate:") < duplicate_percent
