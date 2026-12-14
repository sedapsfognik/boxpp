# Operations

[← The catalogue](../2-catalogue.md) · [The API →](../4-api.md)

Every way money moves in the ledger: 41 operations, one endpoint each (one, `PokerHandSettled`,
waits for the game server and has none yet). An operation is a **template** in the code
(`JournalTemplate`); its number is stored on every entry it posts.

## How an operation is described

Each operation has the same parts:

| Part | Says |
| --- | --- |
| the heading | the operation's name and its endpoint |
| the card | template number, reason (fixed or the caller's), idempotency key, links, the **allowed flows** (the only *from → to* account types it may post), whether it needs an actor |
| **Request** | the fields it takes beyond its base request ([request shapes](#request-shapes)) |
| **Rules** | which accounts move and how much, in order; what is decided on the locked balances |
| **Refused when** | the operation's own refusals (the general ones — closed account, insufficient funds, a reused key — apply everywhere) |
| **Example** | a real request, its receipt and every row it wrote |

## All operations

| # | Operation | Endpoint | Moves |
| --- | --- | --- | --- |
| 1 | [DepositApproved](payments.md#depositapproved--post-depositapprove) | `POST /deposit/approve` | provider → debt first, then available |
| 2 | [DepositHeld](payments.md#depositheld--post-deposithold) | `POST /deposit/hold` | provider → deposit hold |
| 3 | [DepositReleased](payments.md#depositreleased--post-depositrelease) | `POST /deposit/release` | hold → debt first, then available |
| 4 | [DepositRefunded](payments.md#depositrefunded--post-depositrefund) | `POST /deposit/refund` | hold → provider |
| 5 | [WithdrawalRequested](payments.md#withdrawalrequested--post-withdrawalrequest) | `POST /withdrawal/request` | available → pending withdrawal |
| 6 | [WithdrawalPaid](payments.md#withdrawalpaid--post-withdrawalpay) | `POST /withdrawal/pay` | pending → provider (+ fee to the house) |
| 7 | [WithdrawalReturned](payments.md#withdrawalreturned--post-withdrawalreturn) | `POST /withdrawal/return` | pending → available |
| 8 | [WithdrawalWithheld](payments.md#withdrawalwithheld--post-withdrawalwithhold) | `POST /withdrawal/withhold` | pending → withheld |
| 9 | [FundsConfiscated](payments.md#fundsconfiscated--post-fundsconfiscate) | `POST /funds/confiscate` | available, pending or withheld → confiscation |
| 10 | [DepositChargedBack](payments.md#depositchargedback--post-depositcharge_back) | `POST /deposit/charge_back` | available → provider, the rest as debt |
| 11 | [DebtWrittenOff](payments.md#debtwrittenoff--post-debtwrite_off) | `POST /debt/write_off` | bad-debt expense → debt |
| 20 | [PokerWaitlistReserved](poker.md#pokerwaitlistreserved--post-pokerwaitlistreserve) | `POST /poker/waitlist/reserve` | available → waitlist entry |
| 21 | [PokerWaitlistReturned](poker.md#pokerwaitlistreturned--post-pokerwaitlistreturn) | `POST /poker/waitlist/return` | waitlist entry → available (closes it) |
| 22 | [PokerBoughtIn](poker.md#pokerboughtin--post-pokerbuy_in) | `POST /poker/buy_in` | available or a waitlist entry → table |
| 23 | [PokerHandSettled](poker.md#pokerhandsettled--no-endpoint-yet) | — | a hand from the game server's transfers (not exposed) |
| 24 | [PokerCashedOut](poker.md#pokercashedout--post-pokercash_out) | `POST /poker/cash_out` | table → available |
| 25 | [PokerRestored](poker.md#pokerrestored--post-pokerrestore) | `POST /poker/restore` | a crashed table or waitlist entry → available |
| 26 | [PokerRakebackPaid](poker.md#pokerrakebackpaid--post-pokerrakebackpay) | `POST /poker/rakeback/pay` | rakeback expense → available or table |
| 27 | [PokerHandNetsSettled](poker.md#pokerhandnetssettled--post-pokerhand_netssettle) | `POST /poker/hand_nets/settle` | losers → winners, rake → house, rake points |
| 31 | [TournamentRefunded](tournaments.md#tournamentrefunded--post-tournamentrefund) | `POST /tournament/refund` | pool and fee → available, chips burned |
| 33 | [TournamentPrizeAwarded](tournaments.md#tournamentprizeawarded--post-tournamentprizeaward) | `POST /tournament/prize/award` | pool (+ overlay) → available |
| 34 | [TournamentBoughtIn](tournaments.md#tournamentboughtin--post-tournamentbuy_in) | `POST /tournament/buy_in` | available or waitlist → pool and fee; chips issued |
| 36 | [TournamentClosed](tournaments.md#tournamentclosed--post-tournamentclose) | `POST /tournament/close` | the pool's rest → fee income; pool and issuer closed |
| 37 | [TournamentCashedOut](tournaments.md#tournamentcashedout--post-tournamentcash_out) | `POST /tournament/cash_out` | chips burned |
| 41 | [CasinoBetPlaced](casino.md#casinobetplaced--post-casinobetplace) | `POST /casino/bet/place` | available (or a bonus's money) → aggregator |
| 42 | [CasinoWinPaid](casino.md#casinowinpaid--post-casinowinpay) | `POST /casino/win/pay` | aggregator → available (or by the bonus's state) |
| 44 | [CasinoRolledBack](casino.md#casinorolledback--post-casinoroll_back) | `POST /casino/roll_back` | the targets' money back; spent money as debt |
| 45 | [CasinoDepositReserved](casino-bonus.md#casinodepositreserved--post-casinodepositreserve) | `POST /casino/deposit/reserve` | available → bonus deposit |
| 46 | [CasinoDepositReleased](casino-bonus.md#casinodepositreleased--post-casinodepositrelease) | `POST /casino/deposit/release` | bonus deposit → available |
| 47 | [CasinoBonusActivated](casino-bonus.md#casinobonusactivated--post-casinobonusactivate) | `POST /casino/bonus/activate` | the deposit becomes the bonus's; allowance and live flags open |
| 48 | [CasinoBonusWinHeld](casino-bonus.md#casinobonuswinheld--post-casinobonuswinhold) | `POST /casino/bonus/win/hold` | available → held winnings |
| 49 | [CasinoBonusSettled](casino-bonus.md#casinobonussettled--post-casinobonussettle) | `POST /casino/bonus/settle` | winnings and bonus money within the allowance → available; the rest forfeited |
| 50 | [PromoCredited](promotions-and-operations.md#promocredited--post-promocredit) | `POST /promo/credit` | campaign expense → available or table |
| 51 | [CompensationPaid](promotions-and-operations.md#compensationpaid--post-compensationpay) | `POST /compensation/pay` | compensation expense → available |
| 52 | [PayrollPaid](promotions-and-operations.md#payrollpaid--post-payrollpay) | `POST /payroll/pay` | payroll expense ↔ available |
| 53 | [P2pTransferred](promotions-and-operations.md#p2ptransferred--post-p2ptransfer) | `POST /p2p/transfer` | player → player |
| 54 | [ManagedToppedUp](promotions-and-operations.md#managedtoppedup--post-managedtop_up) | `POST /managed/top_up` | managed float → available |
| 55 | [ManagedFlushed](promotions-and-operations.md#managedflushed--post-managedflush) | `POST /managed/flush` | all of available → managed float |
| 60 | [BalanceAdjusted](promotions-and-operations.md#balanceadjusted--post-balanceadjust) | `POST /balance/adjust` | manual adjustment ↔ available |
| 61 | [BalanceOpened](promotions-and-operations.md#balanceopened--post-balanceopen) | `POST /balance/open` | opening balance → available |
| 62 | [CurrencyConverted](promotions-and-operations.md#currencyconverted--post-currencyconvert) | `POST /currency/convert` | available → FX position → available in another currency |
| — | [EntryReversed](corrections-and-refusals.md#entryreversed--post-entryreverse) | `POST /entry/reverse` | any entry's transfers backwards |

Retired numbers, never reused: 30 `TournamentRegister`, 32 `TournamentOverlay`, 35
`TournamentChips`, 40 `CasinoBonusActivate`, 43 `CasinoBonusEnd`.

## Request shapes

Most requests extend one of a few base requests; each operation lists only what it adds.

| Base | Fields | Used by |
| --- | --- | --- |
| `Payment` | `player_id`, `funds` (`Funds`), `provider` (`PaymentProvider`), `transaction_id` (uuid), `provider_tx_id` and `state_row_id` (optional `ExternalRefId`s) | deposits, withdrawals, chargebacks |
| `PaymentHold` | `player_id`, `money_config`, `provider`, `transaction_id`, `provider_tx_id` and `state_row_id` (optional) — no amount: the whole hold moves | `DepositReleased`, `DepositRefunded` |
| `Operation` | `idempotency_key` | `PokerHandNetsSettled` |
| `PlayerOperation` | `player_id`, `idempotency_key` | most player operations |
| `PlayerOperationWithReason` | `PlayerOperation` + `reason_id` (`UpdateBalanceReason`) | operations whose reason the caller chooses |
| `TournamentSeat` | `PlayerOperation` + `tournament_id`, `session_id` (the tournament table the chips sit on) | tournament buy-in, refund, cash-out |
| `CasinoRound` | `player_id`, `aggregator_id`, `round_id`, `aggregator_tx_id`, `bonus_id` (optional), `reason_id` | casino bet, win, rollback |
| `CasinoBonus` | `player_id`, `bonus_id` | bonus activation, settlement |

Every field is required unless marked optional. A request that breaks its model (a missing field,
an amount of 0 where ≥ 1 is required, an unknown enum number) is HTTP 400 before anything runs.
