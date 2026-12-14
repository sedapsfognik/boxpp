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
correct: no overdraft on a non-negative account, closed accounts, idempotency, and the operation's
allowed flows.

## Reasons → endpoints

All endpoints are on the `admin` server. Each takes a list of its operation (a batch) and
answers with one `Receipt` per item; items are posted independently. The table uses these
abbreviations:

- **A**: `player_available`.
- **P(t)**: `player_in_play`, one account per table (or tournament session).
- **W(e)**: `player_in_waitlist`, one account per waitlist entry.
- **PW**: `player_pending_withdrawal`.

| # | Reason | Endpoint | Operation | Moves |
| --- | --- | --- | --- | --- |
| 1 | Initial | `POST /balance/open` | BalanceOpened (61) | house_opening_balance → A. Real money starts at 0 (post nothing); play money and bots get their grant. The caller's key lets #83 post to the same account. |
| 2 | ManualBalanceEdit | `POST /balance/adjust` | BalanceAdjusted (60) | house_manual_adjustment ↔ A. Actor and comment are required. |
| 3 | LogicErrorRestore | `POST /poker/cash_out` (no amount) or `POST /tournament/refund` | PokerCashedOut (24) / TournamentRefunded (31) | Cash table: the whole P(t) → A. Tournament: see #22. |
| 4 | MaintenanceRestore | `POST /poker/restore`; `POST /tournament/refund` | PokerRestored (25) | Hanging P(t) or W(e) → A, per restore run. |
| 5 | DepositApproveByPp | `POST /deposit/approve`, RabbitMQ `DepositApproved` | DepositApproved (1) | provider → A, repaying debt first. |
| 7, 30, 33–40, 42, 46, 47, 54, 84–90 | state-only reasons | — | — | Today they write a transaction row and move no money. The ledger posts nothing. |
| 8, 91 | WithdrawalDeclineByPrm, WithdrawalRejectByRiskManager | `POST /withdrawal/withhold` | WithdrawalWithheld (8) | PW → `player_withheld` (terminal). Today the money leaves the rows; here it stays the player's, unplayable. Player-facing totals leave it out; admin views show it apart. |
| 9, 27, 31, 32, 43, 45, 55, 92 | withdrawal cancels and declines | `POST /withdrawal/return` | WithdrawalReturned (7) | PW → A. The caller sends the total today's code returns: amount + fee + tax for a cancel, the amount only for #27 and #31. |
| 10 | WaitlistReserve | `POST /poker/waitlist/reserve` | PokerWaitlistReserved (20) | A → W(e). |
| 11 | WaitlistReturn | `POST /poker/waitlist/return` | PokerWaitlistReturned (21) | All of W(e) → A, and W(e) closes. |
| 12 | BuyIn | `POST /poker/buy_in` with `waitlist_entry_id` (cash, seating); `POST /tournament/buy_in` (tournament, spin) | PokerBoughtIn (22) / TournamentBoughtIn (34) | W(e) → P(t). The rejoin adjustment W ↔ A is in the same entry. Tournament: see below. |
| 13, 14 | Rebuy, AutoRebuy | `POST /poker/buy_in`; `POST /tournament/buy_in` | PokerBoughtIn (22) / TournamentBoughtIn (34) | A → P(t). The caller posts the amount after its limits. A tournament rebuy or add-on pays the pool and the fee and gets its chips, like the registration. |
| 15 | Cashout | `POST /poker/cash_out` | PokerCashedOut (24) | All of P(t) → A (closes it), or part of it (`amount`). |
| 16, 17, 24, 25 | WinLoss, ShowdownWinLoss (+ Finalization) | `POST /poker/hand_nets/settle` | PokerHandNetsSettled (27) | One entry per hand. Losers' chips → winners, then the hand's `rake` → house_rake. Each player's `participation` rake → their rake points, exactly (see below). A player with `left_table` closes P(t) if the hand empties it. PokerHandSettled (23) replaces it once the game server sends each hand's transfers and rake. |
| 18 | Rakeback | `POST /poker/rakeback/pay` | PokerRakebackPaid (26) | house_rakeback_expense → A (spin) or P(t) (`table_id`). |
| 19, 26, 49–51, 56–59, 62, 63, 65, 66, 69, 95 | bonuses and prizes | `POST /promo/credit` | PromoCredited (50) | house_bonus_expense(campaign) → A. |
| 29, 67 | DepositBonus, KickStarterBonus | `POST /promo/credit` with `table_id` | PromoCredited (50) | house_bonus_expense(campaign) → P(t). |
| 20 | TournamentCashout | `POST /tournament/cash_out` | TournamentCashedOut (37) | Every chip at the session → the issuer, and the account closes. |
| 21 | CalculateTournamentPrize | — | — | No money moves today; nothing is posted. |
| 22, 23 | TournamentLogicErrorRestore, TournamentMaintenanceRestore | `POST /tournament/refund` | TournamentRefunded (31) | pool → A (buy-in), house_fee_income → A (fee), chips burned. |
| 28 | AwardTournamentPrizes | `POST /tournament/prize/award` | TournamentPrizeAwarded (33) | pool → A. house_overlay_expense covers what the pool lacks. One prize per `prize_id`, so a player can win several. |
| 41 | WithdrawalRequestByPlayer | `POST /withdrawal/request` | WithdrawalRequested (5) | A → PW of amount + fee + tax. A confirmed historical-bonus forfeiture goes A → house_bonus_forfeit in the same entry. |
| 44 | WithdrawalApproveByPp | `POST /withdrawal/pay`, RabbitMQ `WithdrawalPaid` | WithdrawalPaid (6) | PW → provider, plus the house's fee. |
| 48, 52 | TransferMoneyP2P, ReceiveMoneyP2P | `POST /p2p/transfer` | P2pTransferred (53) | A → A, one entry (today: two audit rows). |
| 60, 70–73 | VolunteerSalary, Volunteer/Employee sessions and prizes | `POST /payroll/pay` | PayrollPaid (52) | house_payroll_expense ↔ A, signed by the amount (`FundsChange`). The ledger spells #60 VolunteerSalary; the platform's enum keeps VolounteerSalary. |
| 61 | MoralDamageRefund | `POST /compensation/pay` | CompensationPaid (51) | house_compensation_expense → A. |
| 68 | ShowdownBonuses | — | — | A pseudo-reason. Its KickStarter (#67) is a credit to the table. |
| 74, 94 | CasinoBet, CasinoWageringBet | `POST /casino/bet/place` (`partial` for #94, `bonus_id` when a bonus owns the round) | CasinoBetPlaced (41) | A → aggregator. With a bonus: its deposit, then available, then held winnings. |
| 75 | CasinoWin | `POST /casino/win/pay` | CasinoWinPaid (42) | aggregator → A. With a bonus: held while it is live, paid within the allowance after completion, forfeited after a cancel. A win of 0 → `NothingToPost`. |
| 76 | CasinoRefund | `POST /casino/win/pay` (no bet named) or `POST /casino/roll_back` (one target) | CasinoWinPaid (42) / CasinoRolledBack (44) | aggregator → A, or the named bet's money back where it came from. |
| 77 | CasinoRollback | `POST /casino/roll_back` | CasinoRolledBack (44) | Stakes back and wins back, in one entry. More than A holds → `player_debt`. |
| 78 | ManagedPlayerTopUp | `POST /managed/top_up` | ManagedToppedUp (54) | house_managed_float → A. |
| 79 | ManagedPlayerFlushBalance | `POST /managed/flush` | ManagedFlushed (55) | All of A → house_managed_float, read under the lock. |
| 80–82 | DepositRefundedByPrm… | `POST /deposit/refund` (after `POST /deposit/hold`) | DepositRefunded (4) | The held deposit → the provider. A deposit PRM holds goes provider → `player_deposit_hold` with `POST /deposit/hold` (DepositHeld, #102); `POST /deposit/release` (DepositReleased, #103) pays it to the player, debt first. Today the deposit is held without a credit and credited later via #5. |
| 83 | PresavedBalance | `POST /balance/open` | BalanceOpened (61) | house_opening_balance → A, with its own key. |
| 93 | CasinoBonusCompleted | `POST /casino/bonus/settle` (`completed: true`) | CasinoBonusSettled (49) | Held winnings, then bonus money, → A within the allowance. The rest is forfeited. The principal is unlocked. |
| 96 | CasinoBonusForfeiture | `POST /casino/bonus/settle` (`completed: false`); `POST /withdrawal/request` (`bonus_forfeiture`: one entry under the request's reason 41, so 96 isn't stored there) | CasinoBonusSettled (49) / WithdrawalRequested (5) | Held winnings → house_bonus_forfeit, principal → A. |
| 97–101 | CasinoDepositReserved, CasinoDepositReleased, CasinoBonusActivated, TournamentClosed, CurrencyConverted | `POST /casino/deposit/reserve`, `/casino/deposit/release`, `/casino/bonus/activate`, `/tournament/close`, `/currency/convert` | 45, 46, 47, 36, 62 (the same names) | Money the ledger books where account_service moves none or writes no audit row. New in the platform's enum too (HANDOVER, D-R1). |
| 102–106 | DepositHeld, DepositReleased, FundsConfiscated, DepositChargedBack, DebtWrittenOff | `POST /deposit/hold`, `/deposit/release`, `/funds/confiscate`, `/deposit/charge_back`, `/debt/write_off` | 2, 3, 9, 10, 11 (the same names) | Holds, chargebacks, confiscations and debt write-offs, which account_service has no reason for. Confiscation and write-off need an actor and a comment. New in the platform's enum too (HANDOVER, D-R7). |
| 0, 6, 53, 64 | Invalid, PendingWithdrawal, deprecated | — | — | Never posted. account_service throws on them too. |

## The casino bonus wallet

The ledger implements the wallet v2 of `fix/welcome-pack-withdrawal-v2`. The bonus money, wagering
and the rules stay in casino_service. The ledger holds four things:

- **`player_bonus_deposit`**: the qualifying deposit D, keyed by the deposit's uuid from the reserve
  until activation, then by the bonus. It is never spendable elsewhere, which is the branch's debit
  guard (L) by construction.
- **`player_bonus_winnings`**: real winnings held while the bonus is live (casino wins, poker and
  tournament wins via `POST /casino/bonus/win/hold`).
- **`bonus_allowance`**: what the bonus may still pay into real money. It is the cap minus what it
  delivered, in a non-cash money type, and it replaces `cashout_limit`/`delivered`.
- **`bonus_live`** and **`bonus_live_slot`**: one live bonus per player across currencies. They
  replace `active_slot`.

| Branch operation | Endpoint |
| --- | --- |
| A, B: reserve D at approval or before activation | `POST /casino/deposit/reserve` |
| C: release | `POST /casino/deposit/release` (refused once a bonus took it) |
| D: activate (fixed: a cap of 5×D; freespin: no cap, frozen at settle) | `POST /casino/bonus/activate` |
| E: owned stake (74/94) | `POST /casino/bet/place` with `bonus_id` |
| F: owned win (75) | `POST /casino/win/pay` with `bonus_id` |
| G, H: owned refund and rollback (76/77) | `POST /casino/roll_back` with `bonus_id` |
| I: settle, completed or cancelled, and late settles | `POST /casino/bonus/settle` |
| J, K: poker and tournament wins held | `POST /casino/bonus/win/hold` (after the hand or prize posting) |
| M: withdrawal with a quoted historical forfeiture | `POST /withdrawal/request` with `bonus_forfeiture` |
| `bonus/context` `withdrawal_revision` (the legacy unowned-settlement gate) | `GET /players/{p}/withdrawal_revision` (public): the entry of the latest withdrawal request. Casino reads it here instead of storing its own |

Quotes are not in the ledger: their binding and expiry stay in account_service. The first casino
bonus design (bonus money and wagering in the ledger: operations 40 and 43, the accounts
`player_bonus_locked` and `bonus_wager_*`, the `Wager` money type) is retired.

## Participation rake (rake points)

The game server's participation rake is each player's share of the hand's rake, a `double`
(`contribution / pot × potRake`); the pots' rake itself is whole cents. Rakeback, deposit and
referral bonuses are built on the exact shares, so the ledger keeps them exactly, without floats:

- `POST /poker/hand_nets/settle` carries its `idempotency_key` (the game server's, `hand:{table_id}:{hand_id}`
  as the ledger keyed hands before), the hand's `rake` (cents, to `house_rake`) and each player's
  `participation` in points: `llround(rakeDouble × 1,000,000)`.
- The hand issues exactly `rake × 1,000,000` points from `house_rake_points_issuer` to each
  `player_rake_points`, split by the participations with largest remainder. The points' money type is the
  money type's `RakePoints*` (1003 for real-money rake, 1004 for play money), per currency.
- A bonus reads the player's points (`GET /players/{p}/balances`) and pays money rounded once:
  `floor(points × rate / 1,000,000) − already paid`, so the fraction carries to the next payout.
- Reconciliation (I11) checks that the points issued equal `house_rake × 1,000,000` per money config.

Today account_service truncates each hand's participation rake to whole cents in
`total_participation_rake` and keeps the fractions only in `interim_*` doubles.

## What is different on purpose

- **One entry per business event.** A hand, a P2P transfer, a tournament registration or a rollback
  is one all-or-nothing entry, never a batch that can half-commit.
- **Every posting is idempotent**, not only casino ones. A repeated decline webhook can't refund
  twice.
- **Balances can't go negative** except where the chart allows it. A rollback of spent winnings
  becomes `player_debt` instead of a negative available balance.
- **Money is never created or destroyed.** Every credit has a house counterpart:
  - tournament prizes come from a funded pool plus overlay;
  - chips come from an issuer;
  - bonuses come from a campaign's expense.
- **Withheld money stays the player's.** A PRM decline doesn't erase it.
- **Nothing to post is not an error.** A lost casino round, a late settle with no allowance left,
  or an empty flush answers its item with `NothingToPost` (in the 207 Multi-Status list).
