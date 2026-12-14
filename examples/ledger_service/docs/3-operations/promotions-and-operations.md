# Promotions and operations

[← Operations](README.md)

Money the house gives (promotions, compensation, pay), money between players, house-managed
players, staff corrections, balances from outside the ledger, and currency conversion. Each house
payment comes from an account that names **why the house paid**: the promotion budget of a campaign,
compensation, payroll. Reading those accounts is reading the house's costs.

- [PromoCredited](#promocredited--post-promocredit) · [CompensationPaid](#compensationpaid--post-compensationpay) · [PayrollPaid](#payrollpaid--post-payrollpay)
- [P2pTransferred](#p2ptransferred--post-p2ptransfer) · [ManagedToppedUp](#managedtoppedup--post-managedtop_up) · [ManagedFlushed](#managedflushed--post-managedflush)
- [BalanceAdjusted](#balanceadjusted--post-balanceadjust) · [BalanceOpened](#balanceopened--post-balanceopen) · [CurrencyConverted](#currencyconverted--post-currencyconvert)

---

## PromoCredited — `POST /promo/credit`

Every bonus and prize the house pays — referral, sign-up, daily, ad rewards, contest prizes, deposit
bonuses, KickStarter, FireKeeper, promo codes — from the campaign's budget, to available or to the
player's chips at a table.

| | |
| --- | --- |
| Operation | `50 PromoCredited` |
| Reason | the caller's: `19 ReferralBonus`, `26`, `29 DepositBonus`, `49`–`51`, `56`–`59`, `62`, `63`, `65`–`67`, `69`, `95 PromoCodeBonus` ([reasons](../2-catalogue.md#reasons)) |
| Idempotency key | the caller's |
| Links | `Campaign`; `GameSession` when paid to a table |
| Allowed flows | `house_bonus_expense → player_available` · `house_bonus_expense → player_in_play` |

**Request:** `PlayerOperationWithReason` + `campaign_id`, `funds`, `table_id` (optional).

**Rules:** `amount`: `house_bonus_expense(campaign) → player_available`, or `→ player_in_play(table)`.

A campaign needs no setup: its expense account appears with its first credit.

**Example.** Frank gets a €3 sign-up bonus from `welcome-2026`.

<!-- example:promo-credit -->

`POST /promo/credit`

```json
[
  {"player_id": 106, "idempotency_key": "signup-106", "reason_id": 50, "campaign_id": "welcome-2026", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 300}}
]
```

**207** — receipt: `1 Posted`, journal entry **43**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **43** | 50 PromoCredited | 50 SignUpBonus | `signup-106` |

`ledger_journal_entry_link`

| journal_entry_id | type | ref |
|---|---|---|
| 43 | 10 campaign | welcome-2026 |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 65 | #49 house_bonus_expense · welcome-2026 | #48 player_available · p106 | 300 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 129 | 65 | #49 house_bonus_expense · welcome-2026 | 1 | -300 | -300 |
| 130 | 65 | #48 player_available · p106 | 1 | +300 | 300 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #48 player_available · p106 | EUR | new → 300 | 1 | Open |
| #49 house_bonus_expense · welcome-2026 | EUR | new → -300 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 106,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "welcome-2026",
        "status_id": 1,
        "type_id": 50
      }
    ],
    "journal_entry_id": 43,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CompensationPaid — `POST /compensation/pay`

The house makes good a problem it caused.

| | |
| --- | --- |
| Operation | `51 CompensationPaid` |
| Reason | the caller's: `61 MoralDamageRefund` |
| Idempotency key | the caller's |
| Allowed flows | `house_compensation_expense → player_available` |

**Request:** `PlayerOperationWithReason` + `funds`.

**Rules:** `amount`: `house_compensation_expense → player_available`.

<!-- example:compensation-pay -->

`POST /compensation/pay`

```json
[
  {"player_id": 101, "idempotency_key": "compensation-ticket-981", "reason_id": 61, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 300}}
]
```

**207** — receipt: `1 Posted`, journal entry **67**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **67** | 51 CompensationPaid | 61 MoralDamageRefund | `compensation-ticket-981` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 102 | #80 house_compensation_expense · shard 25 | #1 player_available · p101 | 300 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 203 | 102 | #80 house_compensation_expense · shard 25 | 1 | -300 | -300 |
| 204 | 102 | #1 player_available · p101 | 16 | +300 | 3730 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 3430 → 3730 | 15 → 16 | Open |
| #80 house_compensation_expense · shard 25 | EUR | new → -300 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 3730,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -300,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 53
      }
    ],
    "journal_entry_id": 67,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## PayrollPaid — `POST /payroll/pay`

Pay for work — volunteers, employees — credited to the game balance. A **negative** amount takes it
back (the platform's signed end-of-session edits).

| | |
| --- | --- |
| Operation | `52 PayrollPaid` |
| Reason | the caller's: `60 VolunteerSalary`, `70`–`73` (volunteer and employee start/end of session) |
| Idempotency key | the caller's |
| Allowed flows | `house_payroll_expense → player_available` · `player_available → house_payroll_expense` |

**Request:** `PlayerOperationWithReason` + `funds` (`FundsChange`: positive pays, negative takes back;
never 0).

**Rules:** positive: `house_payroll_expense → player_available`; negative: the amount
`player_available → house_payroll_expense`.

**Example — pay.** Bob is paid €10 for volunteering.

<!-- example:payroll-pay -->

`POST /payroll/pay`

```json
[
  {"player_id": 102, "idempotency_key": "payroll-2026-12-102-start", "reason_id": 60, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 1000}}
]
```

**207** — receipt: `1 Posted`, journal entry **68**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **68** | 52 PayrollPaid | 60 VolunteerSalary | `payroll-2026-12-102-start` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 103 | #81 house_payroll_expense · shard 0 | #6 player_available · p102 | 1000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 205 | 103 | #81 house_payroll_expense · shard 0 | 1 | -1000 | -1000 |
| 206 | 103 | #6 player_available · p102 | 11 | +1000 | 5800 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 4800 → 5800 | 10 → 11 | Open |
| #81 house_payroll_expense · shard 0 | EUR | new → -1000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 5800,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -1000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "0",
        "status_id": 1,
        "type_id": 52
      }
    ],
    "journal_entry_id": 68,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — take back.** €2 of it is taken back at the end of the session.

<!-- example:payroll-take-back -->

`POST /payroll/pay`

```json
[
  {"player_id": 102, "idempotency_key": "payroll-2026-12-102-end", "reason_id": 71, "funds": {"money_type_id": 1, "currency_id": 978, "amount": -200}}
]
```

**207** — receipt: `1 Posted`, journal entry **69**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **69** | 52 PayrollPaid | 71 VolunteerEndSession | `payroll-2026-12-102-end` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 104 | #6 player_available · p102 | #81 house_payroll_expense · shard 0 | 200 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 207 | 104 | #6 player_available · p102 | 12 | -200 | 5600 |
| 208 | 104 | #81 house_payroll_expense · shard 0 | 2 | +200 | -800 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 5800 → 5600 | 11 → 12 | Open |
| #81 house_payroll_expense · shard 0 | EUR | -1000 → -800 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 5600,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -800,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "0",
        "status_id": 1,
        "type_id": 52
      }
    ],
    "journal_entry_id": 69,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## P2pTransferred — `POST /p2p/transfer`

One player sends money to another. One entry carries both sides (the platform's reasons 48 and 52
are the same entry here).

| | |
| --- | --- |
| Operation | `53 P2pTransferred` |
| Reason | `48 TransferMoneyP2P`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `player_available → player_available` |

**Request:** `from_player_id`, `to_player_id`, `funds`, `idempotency_key`.

**Rules:** `amount`: `player_available(from) → player_available(to)`.

**Refused when** the sender can't pay (`InsufficientFunds`); sender and receiver are the same
(`Invalid`).

**Example.** Bob sends Carol €70.

<!-- example:p2p-transfer -->

`POST /p2p/transfer`

```json
[
  {"from_player_id": 102, "to_player_id": 103, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 7000}, "idempotency_key": "p2p-bob-carol-1"}
]
```

**207** — receipt: `1 Posted`, journal entry **14**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **14** | 53 P2pTransferred | 48 TransferMoneyP2P | `p2p-bob-carol-1` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 17 | #6 player_available · p102 | #10 player_available · p103 | 7000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 33 | 17 | #6 player_available · p102 | 2 | -7000 | 3000 |
| 34 | 17 | #10 player_available · p103 | 2 | +7000 | 17000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #6 player_available · p102 | EUR | 10000 → 3000 | 1 → 2 | Open |
| #10 player_available · p103 | EUR | 10000 → 17000 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 3000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 102,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 17000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 103,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      }
    ],
    "journal_entry_id": 14,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## ManagedToppedUp — `POST /managed/top_up`

Money the house gives a player it manages (a house account playing on the platform).

| | |
| --- | --- |
| Operation | `54 ManagedToppedUp` |
| Reason | `78 ManagedPlayerTopUp`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `house_managed_float → player_available` |

**Request:** `PlayerOperation` + `funds`.

**Rules:** `amount`: `house_managed_float → player_available`.

**Example.** Dave, a managed player, gets €50.

<!-- example:managed-top-up -->

`POST /managed/top_up`

```json
[
  {"player_id": 104, "idempotency_key": "managed-104-top-up-1", "funds": {"money_type_id": 1, "currency_id": 978, "amount": 5000}}
]
```

**207** — receipt: `1 Posted`, journal entry **70**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **70** | 54 ManagedToppedUp | 78 ManagedPlayerTopUp | `managed-104-top-up-1` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 105 | #83 house_managed_float · shard 50 | #82 player_available · p104 | 5000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 209 | 105 | #83 house_managed_float · shard 50 | 1 | -5000 | -5000 |
| 210 | 105 | #82 player_available · p104 | 1 | +5000 | 5000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #82 player_available · p104 | EUR | new → 5000 | 1 | Open |
| #83 house_managed_float · shard 50 | EUR | new → -5000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 5000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 104,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -5000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "50",
        "status_id": 1,
        "type_id": 57
      }
    ],
    "journal_entry_id": 70,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## ManagedFlushed — `POST /managed/flush`

Everything a managed player has available goes back to the house, whatever it is at that moment.

| | |
| --- | --- |
| Operation | `55 ManagedFlushed` |
| Reason | `79 ManagedPlayerFlushBalance`, fixed |
| Idempotency key | the caller's |
| Allowed flows | `player_available → house_managed_float` |

**Request:** `PlayerOperation` + `money_config`.

**Rules** — on the locked balances: all of `player_available → house_managed_float`. An empty
balance: `NothingToPost`.

<!-- example:managed-flush -->

`POST /managed/flush`

```json
[
  {"player_id": 104, "idempotency_key": "managed-104-flush-1", "money_config": {"money_type_id": 1, "currency_id": 978}}
]
```

**207** — receipt: `1 Posted`, journal entry **71**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **71** | 55 ManagedFlushed | 79 ManagedPlayerFlushBalance | `managed-104-flush-1` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 106 | #82 player_available · p104 | #83 house_managed_float · shard 50 | 5000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 211 | 106 | #82 player_available · p104 | 2 | -5000 | 0 |
| 212 | 106 | #83 house_managed_float · shard 50 | 2 | +5000 | 0 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #82 player_available · p104 | EUR | 5000 → 0 | 1 → 2 | Open |
| #83 house_managed_float · shard 50 | EUR | -5000 → 0 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 104,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 0,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "50",
        "status_id": 1,
        "type_id": 57
      }
    ],
    "journal_entry_id": 71,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## BalanceAdjusted — `POST /balance/adjust`

A manual correction by staff: give or take money, against the house's manual-adjustment account. A
manual operation: actor and comment required.

| | |
| --- | --- |
| Operation | `60 BalanceAdjusted` |
| Reason | the caller's: usually `2 ManualBalanceEdit` |
| Idempotency key | the caller's |
| Needs an actor | yes |
| Allowed flows | `house_manual_adjustment → player_available` · `player_available → house_manual_adjustment` |

**Request:** `PlayerOperationWithReason` + `funds` (`FundsChange`: positive gives, negative takes;
never 0), `actor`, `comment`.

**Rules:** positive: `house_manual_adjustment → player_available`; negative: the amount
`player_available → house_manual_adjustment`.

**Refused when** taking more than available holds (`InsufficientFunds`).

Prefer a [reversal](corrections-and-refusals.md#entryreversed--post-entryreverse) when an entry was
wrong: it keeps the link to what it corrects. An adjustment is for what no entry explains.

**Example — give.** Anna credits Alice €7 for a missed tournament prize.

<!-- example:balance-adjust -->

`POST /balance/adjust`

```json
[
  {"player_id": 101, "idempotency_key": "adjust-ticket-5521", "reason_id": 2, "funds": {"money_type_id": 1, "currency_id": 978, "amount": 700}, "actor": "anna.ops", "comment": "Ticket 5521: missed tournament prize"}
]
```

**207** — receipt: `1 Posted`, journal entry **72**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | actor | comment |
|---|---|---|---|---|---|
| **72** | 60 BalanceAdjusted | 2 ManualBalanceEdit | `adjust-ticket-5521` | anna.ops | Ticket 5521: missed tournament prize |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 107 | #84 house_manual_adjustment · shard 25 | #1 player_available · p101 | 700 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 213 | 107 | #84 house_manual_adjustment · shard 25 | 1 | -700 | -700 |
| 214 | 107 | #1 player_available · p101 | 17 | +700 | 4430 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 3730 → 4430 | 16 → 17 | Open |
| #84 house_manual_adjustment · shard 25 | EUR | new → -700 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 4430,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -700,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 74
      }
    ],
    "journal_entry_id": 72,
    "result": 1
  }
]
```

</details>

<!-- /example -->

**Example — take.** Anna takes back €2 credited twice.

<!-- example:balance-adjust-take -->

`POST /balance/adjust`

```json
[
  {"player_id": 101, "idempotency_key": "adjust-ticket-5530", "reason_id": 2, "funds": {"money_type_id": 1, "currency_id": 978, "amount": -200}, "actor": "anna.ops", "comment": "Ticket 5530: duplicate credit"}
]
```

**207** — receipt: `1 Posted`, journal entry **73**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | actor | comment |
|---|---|---|---|---|---|
| **73** | 60 BalanceAdjusted | 2 ManualBalanceEdit | `adjust-ticket-5530` | anna.ops | Ticket 5530: duplicate credit |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 108 | #1 player_available · p101 | #84 house_manual_adjustment · shard 25 | 200 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 215 | 108 | #1 player_available · p101 | 18 | -200 | 4230 |
| 216 | 108 | #84 house_manual_adjustment · shard 25 | 2 | +200 | -500 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 4430 → 4230 | 17 → 18 | Open |
| #84 house_manual_adjustment · shard 25 | EUR | -700 → -500 | 1 → 2 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 4230,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -500,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 74
      }
    ],
    "journal_entry_id": 73,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## BalanceOpened — `POST /balance/open`

A balance from outside the ledger's history: a starting grant at account creation (play money,
bots), or a presaved balance found at KYC.

| | |
| --- | --- |
| Operation | `61 BalanceOpened` |
| Reason | the caller's: `1 Initial` or `83 PresavedBalance` |
| Idempotency key | the caller's (the library's own default: `opening:<the account's digest>`, once per account) |
| Allowed flows | `house_opening_balance → player_available` · `→ player_in_play` · `→ player_in_waitlist` · `→ player_pending_withdrawal` · `→ player_withheld` |

**Request:** `PlayerOperationWithReason` + `funds`.

**Rules:** `amount`: `house_opening_balance → player_available`.

The other flows are for the cut-over from the old system, which opens every kind of player balance;
the endpoint opens available only.

**Example.** Henry's new play-money account gets its 1,000,000 starting grant.

<!-- example:balance-open -->

`POST /balance/open`

```json
[
  {"player_id": 108, "idempotency_key": "open-108-play", "reason_id": 1, "funds": {"money_type_id": 2, "currency_id": 2002, "amount": 1000000}}
]
```

**207** — receipt: `1 Posted`, journal entry **74**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key |
|---|---|---|---|
| **74** | 61 BalanceOpened | 1 Initial | `open-108-play` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 109 | #86 house_opening_balance · shard 62 | #85 player_available · p108 | 1000000 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 217 | 109 | #86 house_opening_balance · shard 62 | 1 | -1000000 | -1000000 |
| 218 | 109 | #85 player_available · p108 | 1 | +1000000 | 1000000 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #85 player_available · p108 | play money | new → 1000000 | 1 | Open |
| #86 house_opening_balance · shard 62 | play money | new → -1000000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 1000000,
        "currency_id": 2002,
        "money_type_id": 2,
        "owner_id": 108,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -1000000,
        "currency_id": 2002,
        "money_type_id": 2,
        "owner_id": 0,
        "ref": "62",
        "status_id": 1,
        "type_id": 75
      }
    ],
    "journal_entry_id": 74,
    "result": 1
  }
]
```

</details>

<!-- /example -->

---

## CurrencyConverted — `POST /currency/convert`

A player's money converted from one currency to another at the caller's rate. Each currency
balances on its own, through the house's position in it: two transfers, one per currency.

| | |
| --- | --- |
| Operation | `62 CurrencyConverted` |
| Reason | `101 CurrencyConverted`, fixed |
| Idempotency key | the caller's |
| Metadata | `{"rate": "<the rate>"}` |
| Allowed flows | `player_available → house_fx_position` · `house_fx_position → player_available` |

**Request:** `PlayerOperation` + `from` (`Funds`), `to` (`Funds`), `rate` (text, 1–64 characters, as
the caller has it; kept on the entry, never used to compute).

**Rules:**

1. `from`: `player_available(from currency) → house_fx_position(from currency)`.
2. `to`: `house_fx_position(to currency) → player_available(to currency)`.

The ledger doesn't check the rate: it books the two amounts it is given. `house_fx_position` is the
house's exposure per currency.

**Refused when** `from` and `to` are in the same money config (`Invalid`); available can't pay
(`InsufficientFunds`).

**Example.** Alice converts €10 into $10.80.

<!-- example:currency-convert -->

`POST /currency/convert`

```json
[
  {"player_id": 101, "idempotency_key": "fx-101-1", "from": {"money_type_id": 1, "currency_id": 978, "amount": 1000}, "to": {"money_type_id": 1, "currency_id": 840, "amount": 1080}, "rate": "1.08"}
]
```

**207** — receipt: `1 Posted`, journal entry **75**

**Rows written**

`ledger_journal_entry`

| id | operation | reason | idempotency_key | metadata |
|---|---|---|---|---|
| **75** | 62 CurrencyConverted | 101 CurrencyConverted | `fx-101-1` | `{"rate": "1.08"}` |

`ledger_transfer`

| id | from | to | amount |
|---|---|---|---|
| 110 | #1 player_available · p101 | #89 house_fx_position · shard 25 | 1000 |
| 111 | #88 house_fx_position · shard 25 | #87 player_available · p101 | 1080 |

`ledger_posting`

| id | transfer | account | seq | amount | balance_after |
|---|---|---|---|---|---|
| 219 | 110 | #1 player_available · p101 | 19 | -1000 | 3230 |
| 220 | 110 | #89 house_fx_position · shard 25 | 1 | +1000 | 1000 |
| 221 | 111 | #88 house_fx_position · shard 25 | 1 | -1080 | -1080 |
| 222 | 111 | #87 player_available · p101 | 1 | +1080 | 1080 |

`ledger_account` (new or changed rows)

| account | money | balance | seq | status |
|---|---|---|---|---|
| #1 player_available · p101 | EUR | 4230 → 3230 | 18 → 19 | Open |
| #87 player_available · p101 | USD | new → 1080 | 1 | Open |
| #88 house_fx_position · shard 25 | USD | new → -1080 | 1 | Open |
| #89 house_fx_position · shard 25 | EUR | new → 1000 | 1 | Open |

<details><summary>The full response</summary>

```json
[
  {
    "balances": [
      {
        "balance": 1080,
        "currency_id": 840,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": -1080,
        "currency_id": 840,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 73
      },
      {
        "balance": 3230,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 101,
        "ref": "",
        "status_id": 1,
        "type_id": 1
      },
      {
        "balance": 1000,
        "currency_id": 978,
        "money_type_id": 1,
        "owner_id": 0,
        "ref": "25",
        "status_id": 1,
        "type_id": 73
      }
    ],
    "journal_entry_id": 75,
    "result": 1
  }
]
```

</details>

<!-- /example -->
