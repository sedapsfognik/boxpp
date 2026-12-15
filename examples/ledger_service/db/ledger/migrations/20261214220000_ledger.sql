-- The ledger's database: the whole schema and its catalog rows, in one migration (the migrations
-- written while the ledger was built were collapsed into this one before its first production
-- deployment). A schema change after this is a new migration, then `tools/boxpp db snapshot`.
--
-- The catalog rows at the end are generated: run ledger_seed_sql on this file after changing a YAML
-- enum or the chart; a test fails while they differ.

-- migrate:up

-- Catalogs: every enum the journal stores has a table its column references (rows below).
CREATE TABLE ledger_owner_type (
  id            INTEGER     PRIMARY KEY,
  code          VARCHAR(32) NOT NULL UNIQUE,
  has_owner_id  BOOLEAN     NOT NULL                -- player: yes (owner_id = player id); house: no (owner_id = 0)
);

CREATE TABLE ledger_account_ref_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE ledger_link_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE ledger_account_type (
  id             INTEGER       PRIMARY KEY,
  code           VARCHAR(64)   NOT NULL UNIQUE,
  owner_type_id  INTEGER       NOT NULL REFERENCES ledger_owner_type (id),
  ref_type_id    INTEGER       NULL REFERENCES ledger_account_ref_type (id),   -- NULL: the type takes no ref
  allow_negative BOOLEAN       NOT NULL DEFAULT FALSE,
  notes          VARCHAR(1024) NOT NULL
);

CREATE TABLE ledger_account_status (
  id    INTEGER     PRIMARY KEY,   -- AccountStatus.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_operation (
  id    INTEGER     PRIMARY KEY,   -- LedgerOperation.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_reason (
  id    INTEGER     PRIMARY KEY,   -- UpdateBalanceReason.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_money_type (
  id    INTEGER     PRIMARY KEY,   -- MoneyType.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_currency (
  id    INTEGER     PRIMARY KEY,   -- Currency.yaml (ISO 4217 numeric, and the ledger's own)
  code  VARCHAR(64) NOT NULL UNIQUE
);

-- Accounts: balance and seq move with every posting, under the account's lock.
CREATE TABLE ledger_account (
  id             BIGSERIAL      PRIMARY KEY,
  type_id        INTEGER        NOT NULL REFERENCES ledger_account_type (id),
  owner_id       BIGINT         NOT NULL DEFAULT 0,
  money_type_id  INTEGER        NOT NULL REFERENCES ledger_money_type (id),
  currency_id    INTEGER        NOT NULL REFERENCES ledger_currency (id),
  ref            VARCHAR(64)    NOT NULL DEFAULT '',
  balance        BIGINT         NOT NULL DEFAULT 0,
  seq            BIGINT         NOT NULL DEFAULT 0,
  status_id      INTEGER        NOT NULL DEFAULT 1 REFERENCES ledger_account_status (id),   -- 1: AccountStatus Open
  created_at     TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  closed_at      TIMESTAMPTZ(6) NULL,
  -- The identity, owner first: it also serves an owner's accounts (owner_id, type_id), so there is no
  -- second index. With type first, the planner matched a posting's accounts on an (owner_id,
  -- type_id) index and filtered thousands of the house's owner-0 rows (24 ms for two accounts; 0.5 ms
  -- through this key).
  CONSTRAINT uq_ledger_account UNIQUE (owner_id, type_id, money_type_id, currency_id, ref)
);

-- The journal: append-only (invariant I6). No foreign keys between the journal's own tables (entry,
-- link, transfer, posting, account): the engine writes an entry's rows in one statement from ids it
-- has just locked or inserted, and the reconciler checks the journal. With them, every posting
-- checked ~19 keys (an index probe and a key-share lock each) and staging's p99 at rate 100 was
-- 2.1 s; without them 603 ms (HANDOVER, 2026-12-15). The catalog columns keep theirs.
CREATE TABLE ledger_journal_entry (
  id                        BIGSERIAL      PRIMARY KEY,
  operation_id              INTEGER        NOT NULL REFERENCES ledger_operation (id),
  operation_version         INTEGER        NOT NULL,
  reason_id                 INTEGER        NOT NULL REFERENCES ledger_reason (id),
  service                   VARCHAR(32)    NOT NULL,
  idempotency_key           VARCHAR(128)   NULL UNIQUE,
  request_hash              VARCHAR(16)    NOT NULL,     -- same key + different request = IdempotencyConflict
  metadata                  JSONB          NULL,
  reverses_journal_entry_id BIGINT         NULL,
  actor                     VARCHAR(64)    NULL,
  comment                   VARCHAR(1024)  NULL,
  created_at                TIMESTAMPTZ(6) NOT NULL DEFAULT now()
);
-- A journal entry reverses another at most once. Partial: nearly every entry reverses nothing, and a
-- NULL would still be an index insert per posting.
CREATE UNIQUE INDEX uq_ledger_journal_entry_reverses ON ledger_journal_entry (reverses_journal_entry_id)
  WHERE reverses_journal_entry_id IS NOT NULL;

CREATE TABLE ledger_journal_entry_link (
  journal_entry_id BIGINT       NOT NULL,
  type_id          INTEGER      NOT NULL REFERENCES ledger_link_type (id),
  ref              VARCHAR(128) NOT NULL,
  PRIMARY KEY (journal_entry_id, type_id, ref)
);
CREATE INDEX idx_ledger_link_lookup ON ledger_journal_entry_link (type_id, ref);

CREATE TABLE ledger_transfer (
  id               BIGSERIAL      PRIMARY KEY,
  journal_entry_id BIGINT         NOT NULL,
  from_account_id  BIGINT         NOT NULL,
  to_account_id    BIGINT         NOT NULL,
  amount           BIGINT         NOT NULL CHECK (amount > 0),
  group_ref        VARCHAR(32)    NULL,
  created_at       TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  CONSTRAINT ck_ledger_transfer_distinct CHECK (from_account_id <> to_account_id)
);
CREATE INDEX idx_ledger_transfer_entry ON ledger_transfer (journal_entry_id);
-- No index per side: an account's transfers are read through its postings (account_id, seq).

-- Keyed by (account_id, seq), the order of an account's postings: nothing looks a posting up by id,
-- and a second unique index would cost every posting an insert.
CREATE TABLE ledger_posting (
  id               BIGSERIAL      NOT NULL,
  journal_entry_id BIGINT         NOT NULL,
  transfer_id      BIGINT         NOT NULL,
  account_id       BIGINT         NOT NULL,
  seq              BIGINT         NOT NULL,
  amount           BIGINT         NOT NULL CHECK (amount <> 0),
  balance_after    BIGINT         NOT NULL,
  created_at       TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  CONSTRAINT ledger_posting_pkey PRIMARY KEY (account_id, seq)
);
CREATE INDEX idx_ledger_posting_journal ON ledger_posting (journal_entry_id);

CREATE TABLE ledger_reconciliation_checkpoint (
  account_id       BIGINT         PRIMARY KEY REFERENCES ledger_account (id),
  verified_seq     BIGINT         NOT NULL,
  verified_balance BIGINT         NOT NULL,
  verified_at      TIMESTAMPTZ(6) NOT NULL DEFAULT now()
);

-- Append-only: journal entries, links, transfers and postings never change (invariant I6).
-- Defence in depth on top of the grants (INSERT, SELECT only).
CREATE FUNCTION ledger_append_only() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  RAISE EXCEPTION '% is append-only', TG_TABLE_NAME;
END
$$;

CREATE TRIGGER trg_ledger_journal_entry_append_only BEFORE UPDATE OR DELETE ON ledger_journal_entry
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_link_append_only BEFORE UPDATE OR DELETE ON ledger_journal_entry_link
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_transfer_append_only BEFORE UPDATE OR DELETE ON ledger_transfer
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_posting_append_only BEFORE UPDATE OR DELETE ON ledger_posting
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();

-- BEGIN catalog rows: generated by ledger_seed_sql, do not edit
INSERT INTO ledger_account_status (id, code) VALUES (1, 'Open');
INSERT INTO ledger_account_status (id, code) VALUES (2, 'Closed');

INSERT INTO ledger_operation (id, code) VALUES (1, 'DepositApproved');
INSERT INTO ledger_operation (id, code) VALUES (2, 'DepositHeld');
INSERT INTO ledger_operation (id, code) VALUES (3, 'DepositReleased');
INSERT INTO ledger_operation (id, code) VALUES (4, 'DepositRefunded');
INSERT INTO ledger_operation (id, code) VALUES (5, 'WithdrawalRequested');
INSERT INTO ledger_operation (id, code) VALUES (6, 'WithdrawalPaid');
INSERT INTO ledger_operation (id, code) VALUES (7, 'WithdrawalReturned');
INSERT INTO ledger_operation (id, code) VALUES (8, 'WithdrawalWithheld');
INSERT INTO ledger_operation (id, code) VALUES (9, 'FundsConfiscated');
INSERT INTO ledger_operation (id, code) VALUES (10, 'DepositChargedBack');
INSERT INTO ledger_operation (id, code) VALUES (11, 'DebtWrittenOff');
INSERT INTO ledger_operation (id, code) VALUES (20, 'PokerWaitlistReserved');
INSERT INTO ledger_operation (id, code) VALUES (21, 'PokerWaitlistReturned');
INSERT INTO ledger_operation (id, code) VALUES (22, 'PokerBoughtIn');
INSERT INTO ledger_operation (id, code) VALUES (23, 'PokerHandSettled');
INSERT INTO ledger_operation (id, code) VALUES (24, 'PokerCashedOut');
INSERT INTO ledger_operation (id, code) VALUES (25, 'PokerRestored');
INSERT INTO ledger_operation (id, code) VALUES (26, 'PokerRakebackPaid');
INSERT INTO ledger_operation (id, code) VALUES (27, 'PokerHandNetsSettled');
INSERT INTO ledger_operation (id, code) VALUES (31, 'TournamentRefunded');
INSERT INTO ledger_operation (id, code) VALUES (33, 'TournamentPrizeAwarded');
INSERT INTO ledger_operation (id, code) VALUES (34, 'TournamentBoughtIn');
INSERT INTO ledger_operation (id, code) VALUES (36, 'TournamentClosed');
INSERT INTO ledger_operation (id, code) VALUES (37, 'TournamentCashedOut');
INSERT INTO ledger_operation (id, code) VALUES (41, 'CasinoBetPlaced');
INSERT INTO ledger_operation (id, code) VALUES (42, 'CasinoWinPaid');
INSERT INTO ledger_operation (id, code) VALUES (44, 'CasinoRolledBack');
INSERT INTO ledger_operation (id, code) VALUES (45, 'CasinoDepositReserved');
INSERT INTO ledger_operation (id, code) VALUES (46, 'CasinoDepositReleased');
INSERT INTO ledger_operation (id, code) VALUES (47, 'CasinoBonusActivated');
INSERT INTO ledger_operation (id, code) VALUES (48, 'CasinoBonusWinHeld');
INSERT INTO ledger_operation (id, code) VALUES (49, 'CasinoBonusSettled');
INSERT INTO ledger_operation (id, code) VALUES (50, 'PromoCredited');
INSERT INTO ledger_operation (id, code) VALUES (51, 'CompensationPaid');
INSERT INTO ledger_operation (id, code) VALUES (52, 'PayrollPaid');
INSERT INTO ledger_operation (id, code) VALUES (53, 'P2pTransferred');
INSERT INTO ledger_operation (id, code) VALUES (54, 'ManagedToppedUp');
INSERT INTO ledger_operation (id, code) VALUES (55, 'ManagedFlushed');
INSERT INTO ledger_operation (id, code) VALUES (60, 'BalanceAdjusted');
INSERT INTO ledger_operation (id, code) VALUES (61, 'BalanceOpened');
INSERT INTO ledger_operation (id, code) VALUES (62, 'CurrencyConverted');

INSERT INTO ledger_reason (id, code) VALUES (1, 'Initial');
INSERT INTO ledger_reason (id, code) VALUES (2, 'ManualBalanceEdit');
INSERT INTO ledger_reason (id, code) VALUES (3, 'LogicErrorRestore');
INSERT INTO ledger_reason (id, code) VALUES (4, 'MaintenanceRestore');
INSERT INTO ledger_reason (id, code) VALUES (5, 'DepositApproveByPp');
INSERT INTO ledger_reason (id, code) VALUES (6, 'PendingWithdrawal');
INSERT INTO ledger_reason (id, code) VALUES (7, 'WithdrawalApproveByPrm');
INSERT INTO ledger_reason (id, code) VALUES (8, 'WithdrawalDeclineByPrm');
INSERT INTO ledger_reason (id, code) VALUES (9, 'WithdrawalCancelByPlayer');
INSERT INTO ledger_reason (id, code) VALUES (10, 'WaitlistReserve');
INSERT INTO ledger_reason (id, code) VALUES (11, 'WaitlistReturn');
INSERT INTO ledger_reason (id, code) VALUES (12, 'BuyIn');
INSERT INTO ledger_reason (id, code) VALUES (13, 'Rebuy');
INSERT INTO ledger_reason (id, code) VALUES (14, 'AutoRebuy');
INSERT INTO ledger_reason (id, code) VALUES (15, 'Cashout');
INSERT INTO ledger_reason (id, code) VALUES (16, 'WinLoss');
INSERT INTO ledger_reason (id, code) VALUES (17, 'WinLossFinalization');
INSERT INTO ledger_reason (id, code) VALUES (18, 'Rakeback');
INSERT INTO ledger_reason (id, code) VALUES (19, 'ReferralBonus');
INSERT INTO ledger_reason (id, code) VALUES (20, 'TournamentCashout');
INSERT INTO ledger_reason (id, code) VALUES (21, 'CalculateTournamentPrize');
INSERT INTO ledger_reason (id, code) VALUES (22, 'TournamentLogicErrorRestore');
INSERT INTO ledger_reason (id, code) VALUES (23, 'TournamentMaintenanceRestore');
INSERT INTO ledger_reason (id, code) VALUES (24, 'ShowdownWinLoss');
INSERT INTO ledger_reason (id, code) VALUES (25, 'ShowdownWinLossFinalization');
INSERT INTO ledger_reason (id, code) VALUES (26, 'AdMobReward');
INSERT INTO ledger_reason (id, code) VALUES (27, 'WithdrawalWebhookDeclineByPp');
INSERT INTO ledger_reason (id, code) VALUES (28, 'AwardTournamentPrizes');
INSERT INTO ledger_reason (id, code) VALUES (29, 'DepositBonus');
INSERT INTO ledger_reason (id, code) VALUES (30, 'WithdrawalRequestApproveByPp');
INSERT INTO ledger_reason (id, code) VALUES (31, 'WithdrawalRequestDeclineByPp');
INSERT INTO ledger_reason (id, code) VALUES (32, 'WithdrawalCurrencyToPpCurrencyConversionFail');
INSERT INTO ledger_reason (id, code) VALUES (33, 'DepositRequestByPlayer');
INSERT INTO ledger_reason (id, code) VALUES (34, 'DepositLinkGenerationByPp');
INSERT INTO ledger_reason (id, code) VALUES (35, 'DepositLinkGenerationByPpFail');
INSERT INTO ledger_reason (id, code) VALUES (36, 'DepositPreparation');
INSERT INTO ledger_reason (id, code) VALUES (37, 'DepositPreparationFail');
INSERT INTO ledger_reason (id, code) VALUES (38, 'DepositQueueByPp');
INSERT INTO ledger_reason (id, code) VALUES (39, 'DepositDeclineByPp');
INSERT INTO ledger_reason (id, code) VALUES (40, 'DepositCurrencyConversionFail');
INSERT INTO ledger_reason (id, code) VALUES (41, 'WithdrawalRequestByPlayer');
INSERT INTO ledger_reason (id, code) VALUES (42, 'WithdrawalRequestedByPlayerFail');
INSERT INTO ledger_reason (id, code) VALUES (43, 'WithdrawalApproveByPrmFail');
INSERT INTO ledger_reason (id, code) VALUES (44, 'WithdrawalApproveByPp');
INSERT INTO ledger_reason (id, code) VALUES (45, 'WithdrawalCurrencyFromPpCurrencyConversionFail');
INSERT INTO ledger_reason (id, code) VALUES (46, 'DepositRequestByPlayerFail');
INSERT INTO ledger_reason (id, code) VALUES (47, 'WithdrawalWebhookQueueByPp');
INSERT INTO ledger_reason (id, code) VALUES (48, 'TransferMoneyP2P');
INSERT INTO ledger_reason (id, code) VALUES (49, 'SignInBonus');
INSERT INTO ledger_reason (id, code) VALUES (50, 'SignUpBonus');
INSERT INTO ledger_reason (id, code) VALUES (51, 'DailyBonus');
INSERT INTO ledger_reason (id, code) VALUES (52, 'ReceiveMoneyP2P');
INSERT INTO ledger_reason (id, code) VALUES (53, 'ReceiveSignUpBonusDeprecated');
INSERT INTO ledger_reason (id, code) VALUES (54, 'ExpireDepositLink');
INSERT INTO ledger_reason (id, code) VALUES (55, 'WithdrawalCancelByPrm');
INSERT INTO ledger_reason (id, code) VALUES (56, 'CastaCentTicket');
INSERT INTO ledger_reason (id, code) VALUES (57, 'ContestPrize');
INSERT INTO ledger_reason (id, code) VALUES (58, 'CastaCentAdditionalPrize');
INSERT INTO ledger_reason (id, code) VALUES (59, 'CastaDollarAdditionalPrize');
INSERT INTO ledger_reason (id, code) VALUES (60, 'VolunteerSalary');
INSERT INTO ledger_reason (id, code) VALUES (61, 'MoralDamageRefund');
INSERT INTO ledger_reason (id, code) VALUES (62, 'BugBountyPrize');
INSERT INTO ledger_reason (id, code) VALUES (63, 'DobPrize');
INSERT INTO ledger_reason (id, code) VALUES (64, 'ManualBalanceEditDeprecated');
INSERT INTO ledger_reason (id, code) VALUES (65, 'InstantFixedDepositBonus');
INSERT INTO ledger_reason (id, code) VALUES (66, 'FireKeeperBonus');
INSERT INTO ledger_reason (id, code) VALUES (67, 'KickStarterBonus');
INSERT INTO ledger_reason (id, code) VALUES (68, 'ShowdownBonuses');
INSERT INTO ledger_reason (id, code) VALUES (69, 'CastaClanBonus');
INSERT INTO ledger_reason (id, code) VALUES (70, 'VolunteerStartSession');
INSERT INTO ledger_reason (id, code) VALUES (71, 'VolunteerEndSession');
INSERT INTO ledger_reason (id, code) VALUES (72, 'EmployeeStartPrize');
INSERT INTO ledger_reason (id, code) VALUES (73, 'EmployeeEndPrize');
INSERT INTO ledger_reason (id, code) VALUES (74, 'CasinoBet');
INSERT INTO ledger_reason (id, code) VALUES (75, 'CasinoWin');
INSERT INTO ledger_reason (id, code) VALUES (76, 'CasinoRefund');
INSERT INTO ledger_reason (id, code) VALUES (77, 'CasinoRollback');
INSERT INTO ledger_reason (id, code) VALUES (78, 'ManagedPlayerTopUp');
INSERT INTO ledger_reason (id, code) VALUES (79, 'ManagedPlayerFlushBalance');
INSERT INTO ledger_reason (id, code) VALUES (80, 'DepositRefundedByPrmPersonMismatch');
INSERT INTO ledger_reason (id, code) VALUES (81, 'DepositRefundedByPrmNonVerifiedCard');
INSERT INTO ledger_reason (id, code) VALUES (82, 'DepositRefundedByPrmNonVerifiedAccount');
INSERT INTO ledger_reason (id, code) VALUES (83, 'PresavedBalance');
INSERT INTO ledger_reason (id, code) VALUES (84, 'DepositWebhookAuthPending');
INSERT INTO ledger_reason (id, code) VALUES (85, 'DepositWebhookAuthorized');
INSERT INTO ledger_reason (id, code) VALUES (86, 'DepositWebhookRefundPending');
INSERT INTO ledger_reason (id, code) VALUES (87, 'DepositWebhookRefunded');
INSERT INTO ledger_reason (id, code) VALUES (88, 'DepositWebhookRefundedPartially');
INSERT INTO ledger_reason (id, code) VALUES (89, 'DepositWebhookRefundFailed');
INSERT INTO ledger_reason (id, code) VALUES (90, 'WithdrawalApproveByRiskManager');
INSERT INTO ledger_reason (id, code) VALUES (91, 'WithdrawalRejectByRiskManager');
INSERT INTO ledger_reason (id, code) VALUES (92, 'WithdrawalCancelByRiskManager');
INSERT INTO ledger_reason (id, code) VALUES (93, 'CasinoBonusCompleted');
INSERT INTO ledger_reason (id, code) VALUES (94, 'CasinoWageringBet');
INSERT INTO ledger_reason (id, code) VALUES (95, 'PromoCodeBonus');
INSERT INTO ledger_reason (id, code) VALUES (96, 'CasinoBonusForfeiture');
INSERT INTO ledger_reason (id, code) VALUES (97, 'CasinoDepositReserved');
INSERT INTO ledger_reason (id, code) VALUES (98, 'CasinoDepositReleased');
INSERT INTO ledger_reason (id, code) VALUES (99, 'CasinoBonusActivated');
INSERT INTO ledger_reason (id, code) VALUES (100, 'TournamentClosed');
INSERT INTO ledger_reason (id, code) VALUES (101, 'CurrencyConverted');
INSERT INTO ledger_reason (id, code) VALUES (102, 'DepositHeld');
INSERT INTO ledger_reason (id, code) VALUES (103, 'DepositReleased');
INSERT INTO ledger_reason (id, code) VALUES (104, 'FundsConfiscated');
INSERT INTO ledger_reason (id, code) VALUES (105, 'DepositChargedBack');
INSERT INTO ledger_reason (id, code) VALUES (106, 'DebtWrittenOff');

INSERT INTO ledger_money_type (id, code) VALUES (1, 'RealMoney');
INSERT INTO ledger_money_type (id, code) VALUES (2, 'PlayMoney');
INSERT INTO ledger_money_type (id, code) VALUES (3, 'TournamentMoney');
INSERT INTO ledger_money_type (id, code) VALUES (4, 'TournamentChips');
INSERT INTO ledger_money_type (id, code) VALUES (5, 'Token');
INSERT INTO ledger_money_type (id, code) VALUES (1001, 'Allowance');
INSERT INTO ledger_money_type (id, code) VALUES (1002, 'BonusSlot');
INSERT INTO ledger_money_type (id, code) VALUES (1003, 'RakePointsRealMoney');
INSERT INTO ledger_money_type (id, code) VALUES (1004, 'RakePointsPlayMoney');
INSERT INTO ledger_money_type (id, code) VALUES (1005, 'RakePointsTournamentMoney');
INSERT INTO ledger_money_type (id, code) VALUES (1006, 'RakePointsTournamentChips');
INSERT INTO ledger_money_type (id, code) VALUES (1007, 'RakePointsToken');

INSERT INTO ledger_currency (id, code) VALUES (32, 'ARS');
INSERT INTO ledger_currency (id, code) VALUES (398, 'KZT');
INSERT INTO ledger_currency (id, code) VALUES (826, 'GBP');
INSERT INTO ledger_currency (id, code) VALUES (840, 'USD');
INSERT INTO ledger_currency (id, code) VALUES (860, 'UZS');
INSERT INTO ledger_currency (id, code) VALUES (978, 'EUR');
INSERT INTO ledger_currency (id, code) VALUES (980, 'UAH');
INSERT INTO ledger_currency (id, code) VALUES (986, 'BRL');
INSERT INTO ledger_currency (id, code) VALUES (2001, 'TournamentChip');
INSERT INTO ledger_currency (id, code) VALUES (2002, 'PlayMoneyChip');
INSERT INTO ledger_currency (id, code) VALUES (2003, 'CastaCoin');
INSERT INTO ledger_currency (id, code) VALUES (2004, 'USDT');

INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (1, 'player', TRUE);
INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (2, 'house', FALSE);
INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (3, 'external', FALSE);
INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (4, 'pool', FALSE);

INSERT INTO ledger_account_ref_type (id, code) VALUES (1, 'game_session');
INSERT INTO ledger_account_ref_type (id, code) VALUES (2, 'queue_entry');
INSERT INTO ledger_account_ref_type (id, code) VALUES (3, 'competition');
INSERT INTO ledger_account_ref_type (id, code) VALUES (4, 'counterparty');
INSERT INTO ledger_account_ref_type (id, code) VALUES (5, 'campaign');
INSERT INTO ledger_account_ref_type (id, code) VALUES (6, 'bonus');
INSERT INTO ledger_account_ref_type (id, code) VALUES (7, 'shard');
INSERT INTO ledger_account_ref_type (id, code) VALUES (8, 'payment_transaction');
INSERT INTO ledger_account_ref_type (id, code) VALUES (9, 'country');

INSERT INTO ledger_link_type (id, code) VALUES (1, 'payment_transaction');
INSERT INTO ledger_link_type (id, code) VALUES (2, 'payment_transaction_state');
INSERT INTO ledger_link_type (id, code) VALUES (3, 'game_session');
INSERT INTO ledger_link_type (id, code) VALUES (4, 'game_round');
INSERT INTO ledger_link_type (id, code) VALUES (5, 'competition');
INSERT INTO ledger_link_type (id, code) VALUES (6, 'aggregator_tx');
INSERT INTO ledger_link_type (id, code) VALUES (7, 'provider_tx');
INSERT INTO ledger_link_type (id, code) VALUES (8, 'bonus');
INSERT INTO ledger_link_type (id, code) VALUES (9, 'restore_run');
INSERT INTO ledger_link_type (id, code) VALUES (10, 'campaign');
INSERT INTO ledger_link_type (id, code) VALUES (11, 'journal_entry');

INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (1, 'player_available', 1, NULL, FALSE, 'Spendable and withdrawable money. Every credit to a player ends here unless it is locked.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (2, 'player_in_waitlist', 1, 2, FALSE, 'Buy-in reserved while the player waits for a seat. Closed when the entry ends.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (3, 'player_in_play', 1, 1, FALSE, 'Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (4, 'player_pending_withdrawal', 1, NULL, FALSE, 'Money the player asked to withdraw, not yet paid out.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (5, 'player_withheld', 1, 8, FALSE, 'Withdrawal declined by PRM: still the player''s money, not playable or withdrawable. Terminal.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (6, 'player_deposit_hold', 1, 8, FALSE, 'Deposit received from the provider but held for PRM review.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (8, 'player_bonus_deposit', 1, 6, FALSE, 'The qualifying deposit a casino bonus locks: keyed by the deposit''s uuid until the bonus activates, then by the bonus. Playable, not withdrawable.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (9, 'player_debt', 1, NULL, TRUE, 'Player debt from a chargeback, a refund after credit or a casino rollback of spent money. Negative = owed. Deposits repay it first.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (10, 'player_bonus_winnings', 1, 6, FALSE, 'Real winnings held by a live casino bonus: the player''s money, playable, not withdrawable until the bonus settles.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (23, 'bonus_allowance', 1, 6, FALSE, 'What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (money type Allowance). Closed when the bonus is cancelled.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (24, 'bonus_control_source', 2, 7, TRUE, 'Counterpart of bonus allowances and live-bonus slots (money types Allowance and BonusSlot).');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (25, 'bonus_live_slot', 1, NULL, FALSE, '1 while the player has a live casino bonus in the currency (money type BonusSlot): one at a time per currency.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (26, 'bonus_live', 1, 6, FALSE, '1 while this casino bonus is live (money type BonusSlot); closed when it settles.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (27, 'player_rake_points', 1, NULL, FALSE, 'The player''s participation rake, exact (a RakePoints money type: millionths of a minor unit). A counter, not money: the rake itself is in house_rake. Only grows; rakeback, deposit and referral bonuses read it and pay money rounded once.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (28, 'house_rake_points_issuer', 2, 7, TRUE, 'Counterpart of rake attribution (a RakePoints money type): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (30, 'tournament_pool', 4, 3, FALSE, 'Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (31, 'tournament_chip_issuer', 4, 3, TRUE, 'Issues a tournament''s chips (money type TournamentChips): minus the chips in play. Must be 0 when the tournament closes.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (40, 'house_rake', 2, 7, FALSE, 'Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (41, 'house_fee_income', 2, 7, TRUE, 'Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee, a closed pool''s rest). Negative only after refunds.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (42, 'house_confiscation', 2, 7, FALSE, 'Money taken from players for good (FundsConfiscated).');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (43, 'house_bonus_forfeit', 2, 7, FALSE, 'Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (50, 'house_bonus_expense', 2, 5, TRUE, 'Every promotional credit, per campaign.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (51, 'house_rakeback_expense', 2, 7, TRUE, 'Rakeback returned to players.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (52, 'house_payroll_expense', 2, 7, TRUE, 'Money paid to people for work, credited to their game balance.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (53, 'house_compensation_expense', 2, 7, TRUE, 'Money paid to make good a problem the house caused.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (54, 'house_overlay_expense', 2, 7, TRUE, 'Tournament overlay: the house tops up a guaranteed prize pool.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (55, 'house_psp_fee_expense', 2, 4, TRUE, 'Payment-provider fees the house absorbs.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (56, 'house_bad_debt_expense', 2, 7, TRUE, 'Player debt the house writes off.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (57, 'house_managed_float', 2, 7, TRUE, 'Source and sink of money for house-managed players.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (70, 'psp_clearing', 3, 4, TRUE, 'Money in transit with a payment provider; must match its settlement reports.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (71, 'casino_aggregator_clearing', 3, 4, TRUE, 'Money in transit with a casino aggregator (net casino result, GGR).');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (72, 'tax_payable', 3, 9, FALSE, 'Country tax we withhold from players and owe to a tax authority.');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (73, 'house_fx_position', 2, 7, TRUE, 'Open currency exposure from conversions, one per currency (its money config).');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (74, 'house_manual_adjustment', 2, 7, TRUE, 'Counterpart of manual balance edits by staff (actor and comment mandatory).');
INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (75, 'house_opening_balance', 2, 7, TRUE, 'Counterpart of balances that come from outside the ledger''s history: cut-over openings, presaved balances, starting grants.');
-- END catalog rows

-- migrate:down
DROP TABLE ledger_reconciliation_checkpoint, ledger_posting, ledger_transfer, ledger_journal_entry_link, ledger_journal_entry,
  ledger_account, ledger_account_type, ledger_currency, ledger_money_type, ledger_reason, ledger_operation, ledger_account_status,
  ledger_link_type, ledger_account_ref_type, ledger_owner_type;
DROP FUNCTION ledger_append_only();
