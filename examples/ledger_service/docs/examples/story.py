"""The story the documentation's examples tell, in the order it happens.

One ledger, empty at the start. Each step is one HTTP call; a step with an `id` is shown in the
docs (<!-- example:<id> -->), a step without one only sets the scene. A value "@<id>" is the journal entry that step posted. `expect` is the result of
each item (PostingResult), or the HTTP status of a call that isn't a batch: render.py stops when
the ledger answers anything else, so a rule change that alters the story can't slip into the docs.

The cast (player ids): Alice 101, Bob 102, Carol 103, Dave 104 (a house-managed player),
Eve 105 (a casino bonus), Frank 106, Grace 107, Henry 108 (a play-money account).
Money is euros (EUR, ISO 4217 978) in cents unless a step says otherwise.
"""

# PostingResult
POSTED, ALREADY, NOTHING, NO_FUNDS, CLOSED, PRECONDITION, CONFLICT, INVALID = 1, 2, 3, 4, 5, 6, 7, 8

EUR = {"money_type_id": 1, "currency_id": 978}
USD = {"money_type_id": 1, "currency_id": 840}
CHIPS = {"money_type_id": 4, "currency_id": 2001}  # TournamentChips, TournamentChip
PLAY = {"money_type_id": 2, "currency_id": 2002}  # PlayMoney, PlayMoneyChip


def funds(amount, config=EUR):
    return dict(config, amount=amount)


def tx(n):
    """A payment transaction uuid."""
    return f"00000000-0000-4000-8000-{n:012d}"


# PaymentProvider
SKRILL, NETELLER = 1, 3

# UpdateBalanceReason
INITIAL, MANUAL_EDIT, WITHDRAWAL_DECLINE_BY_PRM, WITHDRAWAL_CANCEL_BY_PLAYER = 1, 2, 8, 9
BUY_IN, CASHOUT, WIN_LOSS = 12, 15, 16
TOURNAMENT_LOGIC_ERROR_RESTORE = 22
SIGN_UP_BONUS, VOLUNTEER_SALARY, MORAL_DAMAGE_REFUND, VOLUNTEER_END_SESSION = 50, 60, 61, 71
CASINO_BET, CASINO_WIN, CASINO_ROLLBACK, CASINO_WAGERING_BET = 74, 75, 77, 94
DEPOSIT_REFUNDED_NON_VERIFIED_CARD = 81
LOGIC_ERROR_RESTORE = 3


def deposit(n, player, amount, provider=SKRILL):
    return {"player_id": player, "funds": funds(amount), "provider": provider, "transaction_id": tx(n)}


def bet(player, round_id, tx_id, amount, reason=CASINO_BET, bonus=None, partial=None):
    body = {"player_id": player, "aggregator_id": "evo", "round_id": round_id, "aggregator_tx_id": tx_id, "reason_id": reason, "stake": funds(amount)}
    if bonus:
        body["bonus_id"] = bonus
    if partial is not None:
        body["partial"] = partial
    return body


def win(player, round_id, tx_id, amount, bonus=None):
    body = {"player_id": player, "aggregator_id": "evo", "round_id": round_id, "aggregator_tx_id": tx_id, "reason_id": CASINO_WIN, "funds": funds(amount)}
    if bonus:
        body["bonus_id"] = bonus
    return body


def post(path, body, expect, id=None):
    return {"id": id, "post": path, "body": body if isinstance(body, list) else [body], "expect": expect}


def get(path, id):
    return {"id": id, "get": path, "expect": 200}


STEPS = [
    # --- payments ------------------------------------------------------------------------------
    post("/deposit/approve", deposit(1, 101, 10000), POSTED, "deposit-approve"),
    post("/deposit/approve", deposit(1, 101, 10000), ALREADY, "deposit-approve-again"),
    post("/deposit/approve", deposit(1, 101, 20000), CONFLICT, "refusal-conflict"),
    post("/deposit/hold", deposit(2, 102, 10000, NETELLER), POSTED, "deposit-hold"),
    post("/deposit/release", {"player_id": 102, "money_config": EUR, "provider": NETELLER, "transaction_id": tx(2)}, POSTED, "deposit-release"),
    post("/deposit/hold", deposit(3, 103, 3000), POSTED),
    post(
        "/deposit/refund",
        {"player_id": 103, "money_config": EUR, "provider": SKRILL, "transaction_id": tx(3), "reason_id": DEPOSIT_REFUNDED_NON_VERIFIED_CARD},
        POSTED,
        "deposit-refund",
    ),
    post(
        "/deposit/approve",
        dict(deposit(4, 103, 10000), house_absorbed_fee=funds(200), provider_tx_id="skrill-55012", state_row_id="pay-state-9001"),
        POSTED,
        "deposit-approve-fee",
    ),
    post("/withdrawal/request", deposit(5, 101, 4000), POSTED, "withdrawal-request"),
    post("/withdrawal/pay", dict(deposit(5, 101, 4000), fee_to_house=funds(150), tax=funds(100), tax_country="BR"), POSTED, "withdrawal-pay"),
    post("/withdrawal/request", deposit(6, 101, 1000), POSTED),
    post("/withdrawal/return", dict(deposit(6, 101, 1000), reason_id=WITHDRAWAL_CANCEL_BY_PLAYER), POSTED, "withdrawal-return"),
    post("/withdrawal/request", deposit(7, 101, 500), POSTED),
    post("/withdrawal/withhold", dict(deposit(7, 101, 500), reason_id=WITHDRAWAL_DECLINE_BY_PRM), POSTED, "withdrawal-withhold"),
    post(
        "/funds/confiscate",
        {
            "player_id": 101,
            "idempotency_key": "confiscation-2026-12-14-101",
            "funds": funds(500),
            "from": 3,
            "transaction_id": tx(7),
            "actor": "anna.ops",
            "comment": "Fraud case #4411: withheld withdrawal confiscated",
        },
        POSTED,
        "funds-confiscate",
    ),
    post("/p2p/transfer", {"from_player_id": 102, "to_player_id": 103, "funds": funds(7000), "idempotency_key": "p2p-bob-carol-1"}, POSTED, "p2p-transfer"),
    post("/deposit/charge_back", dict(deposit(2, 102, 10000, NETELLER), provider_status="chargeback-1"), POSTED, "deposit-charge-back"),
    post("/deposit/approve", deposit(8, 102, 10000, NETELLER), POSTED, "deposit-approve-debt"),
    # --- poker ---------------------------------------------------------------------------------
    post("/poker/waitlist/reserve", {"player_id": 101, "idempotency_key": "wl-1:reserve", "waitlist_entry_id": "wl-1", "funds": funds(2000)}, POSTED, "poker-waitlist-reserve"),
    post("/poker/waitlist/return", {"player_id": 101, "idempotency_key": "wl-1:return", "money_config": EUR, "waitlist_entry_id": "wl-1"}, POSTED, "poker-waitlist-return"),
    post("/poker/buy_in", {"player_id": 101, "idempotency_key": "table-7:101:buy-in-1", "reason_id": BUY_IN, "table_id": "table-7", "funds": funds(3000)}, POSTED, "poker-buy-in"),
    post("/poker/waitlist/reserve", {"player_id": 102, "idempotency_key": "wl-2:reserve", "waitlist_entry_id": "wl-2", "funds": funds(2500)}, POSTED),
    post(
        "/poker/buy_in",
        {"player_id": 102, "idempotency_key": "table-7:102:seat", "reason_id": BUY_IN, "table_id": "table-7", "funds": funds(2000), "waitlist_entry_id": "wl-2"},
        POSTED,
        "poker-buy-in-waitlist",
    ),
    post(
        "/poker/hand_nets/settle",
        {
            "idempotency_key": "hand:table-7:1001",
            "table_id": "table-7",
            "hand_id": "1001",
            "rake": funds(50),
            "reason_id": WIN_LOSS,
            "players": [
                {"player_id": 101, "net": funds(-500), "participation": 300000, "left_table": False},
                {"player_id": 102, "net": funds(450), "participation": 200000, "left_table": False},
            ],
        },
        POSTED,
        "poker-hand",
    ),
    post("/poker/rakeback/pay", {"player_id": 101, "idempotency_key": "rakeback-2026-12-14-101", "funds": funds(30)}, POSTED, "poker-rakeback"),
    post(
        "/poker/cash_out",
        {"player_id": 102, "idempotency_key": "table-7:102:cash-out-1", "reason_id": CASHOUT, "table_id": "table-7", "money_config": EUR, "funds": funds(1000)},
        POSTED,
        "poker-cash-out-part",
    ),
    post(
        "/poker/hand_nets/settle",
        {
            "idempotency_key": "hand:table-7:1002",
            "table_id": "table-7",
            "hand_id": "1002",
            "rake": funds(50),
            "reason_id": WIN_LOSS,
            "players": [
                {"player_id": 101, "net": funds(-2500), "participation": 1, "left_table": True},
                {"player_id": 102, "net": funds(2450), "participation": 1, "left_table": False},
            ],
        },
        POSTED,
        "poker-hand-leave",
    ),
    post(
        "/poker/rakeback/pay",
        {"player_id": 101, "idempotency_key": "rakeback-2026-12-14-101-table", "funds": funds(30), "table_id": "table-7"},
        CLOSED,
        "refusal-closed",
    ),
    post(
        "/poker/cash_out",
        {"player_id": 102, "idempotency_key": "table-7:102:leave", "reason_id": CASHOUT, "table_id": "table-7", "money_config": EUR},
        POSTED,
        "poker-cash-out-all",
    ),
    post("/poker/buy_in", {"player_id": 103, "idempotency_key": "table-9:103:buy-in-1", "reason_id": BUY_IN, "table_id": "table-9", "funds": funds(1500)}, POSTED),
    post(
        "/poker/restore",
        {"player_id": 103, "money_config": EUR, "kind": 1, "ref": "table-9", "restore_run_id": "restore-2026-12-14"},
        POSTED,
        "poker-restore",
    ),
    # --- tournaments ---------------------------------------------------------------------------
    post(
        "/tournament/buy_in",
        {
            "player_id": 101,
            "idempotency_key": "T-100:101:register",
            "tournament_id": "T-100",
            "session_id": "T-100-table-1",
            "buy_in": funds(1000),
            "fee": funds(100),
            "chips": funds(10000, CHIPS),
            "reason_id": BUY_IN,
        },
        POSTED,
        "tournament-buy-in",
    ),
    post("/poker/waitlist/reserve", {"player_id": 102, "idempotency_key": "wl-T-100-102:reserve", "waitlist_entry_id": "wl-T-100-102", "funds": funds(1200)}, POSTED),
    post(
        "/tournament/buy_in",
        {
            "player_id": 102,
            "idempotency_key": "T-100:102:register",
            "tournament_id": "T-100",
            "session_id": "T-100-table-1",
            "waitlist_entry_id": "wl-T-100-102",
            "buy_in": funds(1000),
            "fee": funds(100),
            "chips": funds(10000, CHIPS),
            "reason_id": BUY_IN,
        },
        POSTED,
        "tournament-buy-in-waitlist",
    ),
    post(
        "/tournament/buy_in",
        {
            "player_id": 103,
            "idempotency_key": "T-100:103:register",
            "tournament_id": "T-100",
            "session_id": "T-100-table-1",
            "buy_in": funds(1000),
            "fee": funds(100),
            "chips": funds(10000, CHIPS),
            "reason_id": BUY_IN,
        },
        POSTED,
    ),
    post(
        "/tournament/refund",
        {
            "player_id": 103,
            "idempotency_key": "T-100:103:refund",
            "tournament_id": "T-100",
            "session_id": "T-100-table-1",
            "buy_in": funds(1000),
            "fee": funds(100),
            "reason_id": TOURNAMENT_LOGIC_ERROR_RESTORE,
            "chip_config": CHIPS,
        },
        POSTED,
        "tournament-refund",
    ),
    post(
        "/poker/hand_nets/settle",
        {
            "idempotency_key": "hand:T-100-table-1:1",
            "table_id": "T-100-table-1",
            "hand_id": "T-100-1",
            "rake": funds(0, CHIPS),
            "reason_id": WIN_LOSS,
            "players": [
                {"player_id": 101, "net": funds(10000, CHIPS), "participation": 0, "left_table": False},
                {"player_id": 102, "net": funds(-10000, CHIPS), "participation": 0, "left_table": True},
            ],
        },
        POSTED,
        "tournament-hand",
    ),
    post(
        "/tournament/cash_out",
        {"player_id": 101, "idempotency_key": "T-100:101:cash-out", "tournament_id": "T-100", "session_id": "T-100-table-1", "money_config": CHIPS},
        POSTED,
        "tournament-cash-out",
    ),
    post("/tournament/prize/award", {"player_id": 101, "tournament_id": "T-100", "prize_id": "place-1", "funds": funds(1500)}, POSTED, "tournament-prize"),
    post("/tournament/close", {"tournament_id": "T-100", "money_config": EUR, "chip_config": CHIPS}, POSTED, "tournament-close"),
    post(
        "/tournament/buy_in",
        {
            "player_id": 103,
            "idempotency_key": "T-200:103:register",
            "tournament_id": "T-200",
            "session_id": "T-200-table-1",
            "buy_in": funds(500),
            "fee": funds(0),
            "chips": funds(0, CHIPS),
            "reason_id": BUY_IN,
        },
        POSTED,
    ),
    post("/tournament/prize/award", {"player_id": 103, "tournament_id": "T-200", "prize_id": "place-1", "funds": funds(800)}, POSTED, "tournament-prize-overlay"),
    post("/tournament/close", {"tournament_id": "T-200", "money_config": EUR, "chip_config": CHIPS}, NOTHING, "tournament-close-empty"),
    # --- casino --------------------------------------------------------------------------------
    post("/casino/bet/place", bet(101, "round-1", "evo-tx-1", 500), POSTED, "casino-bet"),
    post("/casino/win/pay", win(101, "round-1", "evo-tx-2", 1200), POSTED, "casino-win"),
    post("/casino/bet/place", bet(101, "round-2", "evo-tx-3", 200), POSTED),
    post("/casino/win/pay", win(101, "round-2", "evo-tx-4", 0), NOTHING, "casino-win-zero"),
    post(
        "/promo/credit",
        {"player_id": 106, "idempotency_key": "signup-106", "reason_id": SIGN_UP_BONUS, "campaign_id": "welcome-2026", "funds": funds(300)},
        POSTED,
        "promo-credit",
    ),
    post("/casino/bet/place", bet(106, "round-3", "evo-tx-5", 500, reason=CASINO_WAGERING_BET, partial=True), POSTED, "casino-bet-partial"),
    post("/p2p/transfer", {"from_player_id": 106, "to_player_id": 101, "funds": funds(100), "idempotency_key": "p2p-frank-alice-1"}, NO_FUNDS, "refusal-insufficient"),
    post("/p2p/transfer", {"from_player_id": 101, "to_player_id": 101, "funds": funds(100), "idempotency_key": "p2p-alice-alice-1"}, INVALID, "refusal-invalid"),
    post(
        "/p2p/transfer",
        [
            {"from_player_id": 102, "to_player_id": 103, "funds": funds(500), "idempotency_key": "p2p-bob-carol-2"},
            {"from_player_id": 102, "to_player_id": 103, "funds": funds(0), "idempotency_key": "p2p-bob-carol-3"},
        ],
        400,
        "refusal-bad-request",
    ),
    post("/deposit/approve", deposit(9, 107, 1000), POSTED),
    post("/casino/bet/place", bet(107, "round-4", "evo-tx-6", 1000), POSTED),
    post("/casino/win/pay", win(107, "round-4", "evo-tx-7", 5000), POSTED),
    post("/withdrawal/request", deposit(10, 107, 4500), POSTED),
    post(
        "/casino/roll_back",
        {
            "player_id": 107,
            "aggregator_id": "evo",
            "round_id": "round-4",
            "aggregator_tx_id": "evo-tx-8",
            "reason_id": CASINO_ROLLBACK,
            "money_config": EUR,
            "target_tx_ids": ["evo-tx-6", "evo-tx-7"],
        },
        POSTED,
        "casino-roll-back",
    ),
    post(
        "/debt/write_off",
        {"player_id": 107, "idempotency_key": "write-off-107-1", "money_config": EUR, "actor": "anna.ops", "comment": "Casino rollback debt, not collectable"},
        POSTED,
        "debt-write-off",
    ),
    # --- the casino bonus (wallet v2) ---------------------------------------------------------
    post("/deposit/approve", deposit(11, 105, 10000), POSTED),
    post("/casino/deposit/reserve", {"player_id": 105, "deposit_id": tx(11), "funds": funds(10000)}, POSTED, "casino-deposit-reserve"),
    post(
        "/casino/bonus/activate",
        {"player_id": 105, "bonus_id": "bonus-e1", "deposit_id": tx(11), "money_config": EUR, "cashout_cap": funds(50000)},
        POSTED,
        "casino-bonus-activate",
    ),
    post("/deposit/approve", deposit(12, 105, 2000), POSTED),
    post("/casino/bet/place", bet(105, "round-5", "evo-tx-9", 3000, bonus="bonus-e1"), POSTED, "casino-bonus-bet"),
    post("/casino/win/pay", win(105, "round-5", "evo-tx-10", 8000, bonus="bonus-e1"), POSTED, "casino-bonus-win"),
    post(
        "/casino/bonus/win/hold",
        {"player_id": 105, "idempotency_key": "hold:hand:table-3:77:105", "reason_id": WIN_LOSS, "bonus_id": "bonus-e1", "funds": funds(1000)},
        POSTED,
        "casino-bonus-win-hold",
    ),
    post(
        "/casino/bonus/settle",
        {
            "player_id": 105,
            "bonus_id": "bonus-e1",
            "campaign_id": "welcome-v2",
            "settlement_id": "bonus-e1",
            "bonus_balance": funds(4000),
            "completed": True,
        },
        POSTED,
        "casino-bonus-settle",
    ),
    post(
        "/casino/bonus/settle",
        {
            "player_id": 105,
            "bonus_id": "bonus-e1",
            "campaign_id": "welcome-v2",
            "settlement_id": "late-win-1",
            "bonus_balance": funds(2000),
            "completed": True,
        },
        POSTED,
        "casino-bonus-settle-late",
    ),
    post("/casino/bonus/activate", {"player_id": 105, "bonus_id": "bonus-e2", "money_config": EUR}, POSTED, "casino-bonus-activate-freespins"),
    post("/casino/win/pay", win(105, "round-6", "evo-tx-11", 1500, bonus="bonus-e2"), POSTED),
    post(
        "/casino/bonus/settle",
        {
            "player_id": 105,
            "bonus_id": "bonus-e2",
            "campaign_id": "welcome-v2",
            "settlement_id": "bonus-e2",
            "bonus_balance": funds(0),
            "completed": False,
        },
        POSTED,
        "casino-bonus-cancel",
    ),
    post("/casino/win/pay", win(105, "round-6", "evo-tx-12", 700, bonus="bonus-e2"), POSTED, "casino-bonus-win-after-cancel"),
    post("/deposit/approve", deposit(13, 105, 2000), POSTED),
    post("/casino/deposit/reserve", {"player_id": 105, "deposit_id": tx(13), "funds": funds(2000)}, POSTED),
    post("/casino/deposit/release", {"player_id": 105, "money_config": EUR, "deposit_id": tx(13)}, POSTED, "casino-deposit-release"),
    # --- promotions, transfers and operations -------------------------------------------------
    post(
        "/compensation/pay",
        {"player_id": 101, "idempotency_key": "compensation-ticket-981", "reason_id": MORAL_DAMAGE_REFUND, "funds": funds(300)},
        POSTED,
        "compensation-pay",
    ),
    post(
        "/payroll/pay",
        {"player_id": 102, "idempotency_key": "payroll-2026-12-102-start", "reason_id": VOLUNTEER_SALARY, "funds": funds(1000)},
        POSTED,
        "payroll-pay",
    ),
    post(
        "/payroll/pay",
        {"player_id": 102, "idempotency_key": "payroll-2026-12-102-end", "reason_id": VOLUNTEER_END_SESSION, "funds": funds(-200)},
        POSTED,
        "payroll-take-back",
    ),
    post("/managed/top_up", {"player_id": 104, "idempotency_key": "managed-104-top-up-1", "funds": funds(5000)}, POSTED, "managed-top-up"),
    post("/managed/flush", {"player_id": 104, "idempotency_key": "managed-104-flush-1", "money_config": EUR}, POSTED, "managed-flush"),
    post(
        "/balance/adjust",
        {"player_id": 101, "idempotency_key": "adjust-ticket-5521", "reason_id": MANUAL_EDIT, "funds": funds(700), "actor": "anna.ops", "comment": "Ticket 5521: missed tournament prize"},
        POSTED,
        "balance-adjust",
    ),
    post(
        "/balance/adjust",
        {"player_id": 101, "idempotency_key": "adjust-ticket-5530", "reason_id": MANUAL_EDIT, "funds": funds(-200), "actor": "anna.ops", "comment": "Ticket 5530: duplicate credit"},
        POSTED,
        "balance-adjust-take",
    ),
    post("/balance/open", {"player_id": 108, "idempotency_key": "open-108-play", "reason_id": INITIAL, "funds": funds(1000000, PLAY)}, POSTED, "balance-open"),
    post(
        "/currency/convert",
        {"player_id": 101, "idempotency_key": "fx-101-1", "from": funds(1000), "to": funds(1080, USD), "rate": "1.08"},
        POSTED,
        "currency-convert",
    ),
    post(
        "/entry/reverse",
        {"journal_entry_id": "@compensation-pay", "actor": "anna.ops", "comment": "Compensation paid to the wrong player", "reason_id": LOGIC_ERROR_RESTORE},
        POSTED,
        "entry-reverse",
    ),
    post(
        "/entry/reverse",
        {"journal_entry_id": "@compensation-pay", "actor": "anna.ops", "comment": "Compensation paid to the wrong player", "reason_id": LOGIC_ERROR_RESTORE},
        ALREADY,
        "entry-reverse-again",
    ),
    post(
        "/entry/reverse",
        {"journal_entry_id": "@entry-reverse", "actor": "anna.ops", "comment": "Undo the undo", "reason_id": LOGIC_ERROR_RESTORE},
        INVALID,
        "entry-reverse-reversal",
    ),
    post(
        "/p2p/transfer",
        [
            {"from_player_id": 103, "to_player_id": 102, "funds": funds(500), "idempotency_key": "p2p-carol-bob-1"},
            {"from_player_id": 106, "to_player_id": 102, "funds": funds(500), "idempotency_key": "p2p-frank-bob-1"},
        ],
        [POSTED, NO_FUNDS],
        "batch",
    ),
    # --- reads ---------------------------------------------------------------------------------
    get("/players/101/balances", "read-balances"),
    get("/entries/1", "read-entry"),
    get("/players/107/withdrawal_revision", "read-withdrawal-revision"),
]
