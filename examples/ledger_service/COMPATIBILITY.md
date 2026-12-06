# Compatibility with account_service

Every balance operation account_service performs today has a ledger endpoint, so its custom
balance updates can move to the ledger through the generated client. This page maps each
`UpdateBalanceReason` to the endpoint that books it, and lists what is different on purpose.

The source of truth for today's behaviour is `services/account_service` on
`feature/double-entry-ledger` (`BalanceController`, `RestoreApi`, `BalanceStorageMysqlImpl`). The
casino bonus wallet v2 is from `origin/fix/welcome-pack-withdrawal-v2`, which casino_service
`develop` already calls (account_service hasn't merged it yet).

**Limits stay with the callers.** Today's checks happen before the money moves:
- the problem-gambler registry;
- low balance, and the "play your last money" buy-in;
- game-transfer, open-tables and time limits;
- deposit and withdrawal limits;
- the payout-account match against KYC;
- the daily-bonus period and the birthday prize.

The caller applies them and posts the amount it allowed. The ledger enforces only what keeps it
correct: no overdraft on a non-negative account, closed accounts, idempotency, and the template's
allowed flows.

## Reasons → endpoints

All endpoints are on the `admin` server and answer with a `Receipt`. The table uses these
abbreviations:

- **A**: `player_available`.
- **P(t)**: `player_in_play`, one account per table (or tournament session).
- **W(e)**: `player_in_waitlist`, one account per waitlist entry.
- **PW**: `player_pending_withdrawal`.

| # | Reason | Endpoint | Template | Moves |
| --- | --- | --- | --- | --- |
| 1 | Initial | `POST /openings` | opening_balance (61) | migration_opening → A. Real money starts at 0 (post nothing); play money and bots get their grant. The caller's key lets #83 post to the same account. |
| 2 | ManualBalanceEdit | `POST /adjustments` | manual_adjustment (60) | manual_adjustment ↔ A. Actor and comment are required. |
| 3 | LogicErrorRestore | `POST /poker/cashouts` (no amount) or `POST /tournaments/refunds` | cashout (24) / tournament_unregister (31) | Cash table: the whole P(t) → A. Tournament: see #22. |
| 4 | MaintenanceRestore | `POST /poker/restores`; `POST /tournaments/refunds` | maintenance_restore (25) | Hanging P(t) or W(e) → A, per restore run. |
| 5 | DepositApproveByPp | `POST /deposits`, RabbitMQ `DepositApproved` | deposit_approve (1) | provider → A, repaying debt first. |
| 7, 30, 33–40, 42, 46, 47, 54, 84–90 | state-only reasons | — | — | Today they write a transaction row and move no money. The ledger posts nothing. |
| 8, 91 | WithdrawalDeclineByPrm, WithdrawalRejectByRiskManager | `POST /withdrawals/withheld` | withdrawal_withhold (8) | PW → `player_withheld` (terminal). Today the money leaves the rows; here it stays the player's, unplayable. Player-facing totals leave it out; admin views show it apart. |
| 9, 27, 31, 32, 43, 45, 55, 92 | withdrawal cancels and declines | `POST /withdrawals/returned` | withdrawal_return (7) | PW → A. The caller sends the total today's code returns: amount + fee + tax for a cancel, the amount only for #27 and #31. |
| 10 | WaitlistReserve | `POST /poker/waitlist/reserve` | waitlist_reserve (20) | A → W(e). |
| 11 | WaitlistReturn | `POST /poker/waitlist/return` | waitlist_return (21) | All of W(e) → A, and W(e) closes. |
| 12 | BuyIn | `POST /poker/seats` (cash, from the entry); `POST /tournaments/buy_ins` (tournament, spin) | buy_in (22) / tournament_buy_in (34) | W(e) → P(t). The rejoin adjustment W ↔ A is in the same entry. Tournament: see below. |
| 13, 14 | Rebuy, AutoRebuy | `POST /poker/buy_ins` | buy_in (22) | A → P(t). The caller posts the amount after its limits. |
| 15 | Cashout | `POST /poker/cashouts` | cashout (24) | All of P(t) → A (closes it), or part of it (`amount`). |
| 16, 17, 24, 25 | WinLoss, ShowdownWinLoss (+ Finalization) | `POST /poker/hands` | hand_settlement_net (27) | One entry per hand. Losers' chips → winners, then the hand's `rake` → house_rake. Each player's `participation` rake → their rake points, exactly (see below). A player with `left_table` closes P(t) if the hand empties it. |
| 18 | Rakeback | `POST /promotions/rakeback` | rakeback (26) | house_rakeback_expense → A (spin) or P(t) (`table`). |
| 19, 26, 49–51, 56–59, 62, 63, 65, 66, 69, 95 | bonuses and prizes | `POST /promotions/credits` | promo_credit (50) | house_bonus_expense(campaign) → A. |
| 29, 67 | DepositBonus, KickStarterBonus | `POST /promotions/credits` with `table` | promo_credit (50) | house_bonus_expense(campaign) → P(t). |
| 20 | TournamentCashout | `POST /tournaments/cashouts` | tournament_chips (35) | Every chip at the session → the issuer, and the account closes. |
| 21 | CalculateTournamentPrize | — | — | No money moves today; nothing is posted. |
| 22, 23 | TournamentLogicErrorRestore, TournamentMaintenanceRestore | `POST /tournaments/refunds` | tournament_unregister (31) | pool → A (buy-in), house_fee_income → A (fee), chips burned. |
| 28 | AwardTournamentPrizes | `POST /tournaments/prizes` | tournament_prize (33) | pool → A. house_overlay_expense covers what the pool lacks. One prize per `place`, so a player can win several. |
| 41 | WithdrawalRequestByPlayer | `POST /withdrawals` | withdrawal_request (5) | A → PW of amount + fee + tax. A confirmed historical-bonus forfeiture goes A → house_bonus_forfeit in the same entry. |
| 44 | WithdrawalApproveByPp | `POST /withdrawals/paid`, RabbitMQ `WithdrawalPaid` | withdrawal_paid (6) | PW → provider, plus the house's fee. |
| 48, 52 | TransferMoneyP2P, ReceiveMoneyP2P | `POST /transfers` | p2p_transfer (53) | A → A, one entry (today: two audit rows). |
| 60, 70–73 | VolounteerSalary, Volunteer/Employee sessions and prizes | `POST /payroll` | payroll (52) | house_payroll_expense ↔ A, signed by the amount (`FundsChange`). |
| 61 | MoralDamageRefund | `POST /promotions/compensations` | compensation (51) | house_compensation_expense → A. |
| 68 | ShowdownBonuses | — | — | A pseudo-reason. Its KickStarter (#67) is a credit to the table. |
| 74, 94 | CasinoBet, CasinoWageringBet | `POST /casino/bets` (`partial` for #94, `bonus` when a v2 bonus owns the round) | casino_bet (41) | A → aggregator. With a bonus: principal, then free money, then held winnings. |
| 75 | CasinoWin | `POST /casino/wins` | casino_win (42) | aggregator → A. With a bonus: held while it is live, paid within the allowance after completion, forfeited after a cancel. A win of 0 → `NothingToPost`. |
| 76 | CasinoRefund | `POST /casino/wins` (no bet named) or `POST /casino/rollbacks` (one target) | casino_win (42) / casino_rollback (44) | aggregator → A, or the named bet's money back where it came from. |
| 77 | CasinoRollback | `POST /casino/rollbacks` | casino_rollback (44) | Stakes back and wins back, in one entry. More than A holds → `player_receivable` (debt). |
| 78 | ManagedPlayerTopUp | `POST /managed/top_ups` | managed_float (54) | house_managed_float → A. |
| 79 | ManagedPlayerFlushBalance | `POST /managed/flushes` | managed_float (54) | All of A → house_managed_float, read under the lock. |
| 80–82 | DepositRefundedByPrm… | — then `POST /deposits` | — / deposit_approve (1) | Today the deposit is held without a credit and credited later via #5, so the ledger posts at #5. `deposit_hold` (2) is there for when holds should be booked. |
| 83 | PresavedBalance | `POST /openings` | opening_balance (61) | migration_opening → A, with its own key. |
| 93 | CasinoBonusCompleted | `POST /casino/bonuses/settle` (`completed: true`) | casino_wallet_settle (49) | Held winnings, then bonus money, → A within the allowance. The rest is forfeited. The principal is unlocked. |
| 96 | CasinoBonusForfeiture | `POST /casino/bonuses/settle` (`completed: false`); `POST /withdrawals` (`bonus_forfeiture`) | casino_wallet_settle (49) / withdrawal_request (5) | Held winnings → house_bonus_forfeit, principal → A. |
| 97–101 | CasinoDepositReserve, CasinoDepositRelease, CasinoBonusActivate, TournamentPoolClose, CurrencyConversion | the casino deposit reserve and release, bonus activation, tournament close and FX conversion endpoints | 45, 46, 47, 36, 62 | Money the ledger books where account_service moves none or writes no audit row. New in the platform's enum too (HANDOVER, D-R1). |
| 0, 6, 53, 64 | Invalid, PendingWithdrawal, deprecated | — | — | Never posted. account_service throws on them too. |

## The casino bonus wallet (v2)

The ledger implements v2 from `fix/welcome-pack-withdrawal-v2`. The bonus money, wagering and the
rules stay in casino_service. The ledger holds four things:

- **`player_restricted`**: the qualifying deposit D, keyed by the deposit's uuid from the reserve
  until activation, then by the bonus. It is never spendable elsewhere, which is the branch's debit
  guard (L) by construction.
- **`player_bonus_winnings`**: real winnings held while the bonus is live (casino wins, poker and
  tournament wins via `POST /casino/bonuses/hold`).
- **`bonus_allowance`**: what the bonus may still pay into real money. It is the cap minus what it
  delivered, in a non-cash unit, and it replaces `cashout_limit`/`delivered`.
- **`bonus_live`** and **`bonus_live_slot`**: one live bonus per player across currencies. They
  replace `active_slot`.

| Branch operation | Endpoint |
| --- | --- |
| A, B: reserve D at approval or before activation | `POST /casino/deposits/reserve` |
| C: release | `POST /casino/deposits/release` (refused once a bonus took it) |
| D: activate (fixed: a cap of 5×D; freespin: no cap, frozen at settle) | `POST /casino/bonuses/activate` |
| E: owned stake (74/94) | `POST /casino/bets` with `bonus` |
| F: owned win (75) | `POST /casino/wins` with `bonus` |
| G, H: owned refund and rollback (76/77) | `POST /casino/rollbacks` with `bonus` |
| I: settle, completed or cancelled, and late settles | `POST /casino/bonuses/settle` |
| J, K: poker and tournament wins held | `POST /casino/bonuses/hold` (after the hand or prize posting) |
| M: withdrawal with a quoted historical forfeiture | `POST /withdrawals` with `bonus_forfeiture` |
| `bonus/context` `withdrawal_revision` (the legacy unowned-settlement gate) | `GET /players/{p}/withdrawal_revision` (public): the entry of the latest withdrawal request. Casino reads it here instead of storing its own |

Two branch features are not in the ledger:

- **Quotes:** their binding and expiry stay in account_service.
- **The older casino templates (`casino_bonus_activate`, `casino_bonus_end`: bonus money and
  wagering in the ledger):** they remain in the library as the alternative design. The service
  doesn't expose them.

## Participation rake (rake points)

The game server's participation rake is each player's share of the hand's rake, a `double`
(`contribution / pot × potRake`); the pots' rake itself is whole cents. Rakeback, deposit and
referral bonuses are built on the exact shares, so the ledger keeps them exactly, without floats:

- `POST /poker/hands` carries the hand's `rake` (cents, to `house_rake`) and each player's
  `participation` in points: `llround(rakeDouble × 1,000,000)`.
- The hand issues exactly `rake × 1,000,000` points from `rake_points_issuer` to each
  `player_rake_points`, split by the participations with largest remainder. The points unit is
  `1100 + money type` (1101 for real-money rake, 1102 for play money), per currency.
- A bonus reads the player's points (`GET /players/{p}/balances`) and pays money rounded once:
  `floor(points × rate / 1,000,000) − already paid`, so the fraction carries to the next payout.
- Reconciliation (I11) checks that the points issued equal `house_rake × 1,000,000` per unit.

Today account_service truncates each hand's participation rake to whole cents in
`total_participation_rake` and keeps the fractions only in `interim_*` doubles.

## What is different on purpose

- **One entry per business event.** A hand, a P2P transfer, a tournament registration or a rollback
  is one all-or-nothing entry, never a batch that can half-commit.
- **Every posting is idempotent**, not only casino ones. A repeated decline webhook can't refund
  twice.
- **Balances can't go negative** except where the chart allows it. A rollback of spent winnings
  becomes `player_receivable` debt instead of a negative available balance.
- **Money is never created or destroyed.** Every credit has a house counterpart:
  - tournament prizes come from a funded pool plus overlay;
  - chips come from an issuer;
  - bonuses come from a campaign's expense.
- **Withheld money stays the player's.** A PRM decline doesn't erase it.
- **Nothing to post is not an error.** A lost casino round, a late settle with no allowance left,
  or an empty flush answers 200 with `NothingToPost`.
