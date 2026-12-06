-- Generated from ledger::chart::standardCatalog() (ledger/src/templates/chart.cpp). Do not edit by
-- hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_seed_sql.

-- migrate:up
INSERT INTO ledger_owner_kind (id, code, has_owner_id) VALUES (1, 'player', TRUE);
INSERT INTO ledger_owner_kind (id, code, has_owner_id) VALUES (2, 'house', FALSE);
INSERT INTO ledger_owner_kind (id, code, has_owner_id) VALUES (3, 'external', FALSE);
INSERT INTO ledger_owner_kind (id, code, has_owner_id) VALUES (4, 'pool', FALSE);

INSERT INTO ledger_ref_kind (id, code) VALUES (1, 'game_session');
INSERT INTO ledger_ref_kind (id, code) VALUES (2, 'queue_entry');
INSERT INTO ledger_ref_kind (id, code) VALUES (3, 'competition');
INSERT INTO ledger_ref_kind (id, code) VALUES (4, 'counterparty');
INSERT INTO ledger_ref_kind (id, code) VALUES (5, 'campaign');
INSERT INTO ledger_ref_kind (id, code) VALUES (6, 'bonus');
INSERT INTO ledger_ref_kind (id, code) VALUES (7, 'shard');
INSERT INTO ledger_ref_kind (id, code) VALUES (8, 'transaction');
INSERT INTO ledger_ref_kind (id, code) VALUES (9, 'country');

INSERT INTO ledger_link_kind (id, code) VALUES (1, 'payment_transaction');
INSERT INTO ledger_link_kind (id, code) VALUES (2, 'payment_transaction_state');
INSERT INTO ledger_link_kind (id, code) VALUES (3, 'game_session');
INSERT INTO ledger_link_kind (id, code) VALUES (4, 'game_round');
INSERT INTO ledger_link_kind (id, code) VALUES (5, 'competition');
INSERT INTO ledger_link_kind (id, code) VALUES (6, 'aggregator_tx');
INSERT INTO ledger_link_kind (id, code) VALUES (7, 'provider_tx');
INSERT INTO ledger_link_kind (id, code) VALUES (8, 'bonus');
INSERT INTO ledger_link_kind (id, code) VALUES (9, 'restore_run');
INSERT INTO ledger_link_kind (id, code) VALUES (10, 'campaign');
INSERT INTO ledger_link_kind (id, code) VALUES (11, 'journal_entry');

INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (1, 'player_available', 1, NULL, FALSE, 'Spendable and withdrawable money. Every credit to a player ends here unless it is locked.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (2, 'player_in_waitlist', 1, 2, FALSE, 'Buy-in reserved while the player waits for a seat. Closed when the entry ends.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (3, 'player_in_play', 1, 1, FALSE, 'Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (4, 'player_pending_withdrawal', 1, NULL, FALSE, 'Money the player asked to withdraw, not yet paid out.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (5, 'player_withheld', 1, 8, FALSE, 'Withdrawal declined by PRM: still the player''s money, not playable or withdrawable. Terminal.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (6, 'player_deposit_hold', 1, 8, FALSE, 'Deposit received from the provider but held for PRM review.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (7, 'player_bonus_locked', 1, 6, FALSE, 'Casino bonus money, one ledger account per activated bonus. Playable on eligible games, not withdrawable.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (8, 'player_restricted', 1, 6, FALSE, 'Deposit money a casino bonus locks: the qualifying deposit, keyed by the deposit''s uuid until the bonus activates, then by the bonus. Playable, not withdrawable.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (9, 'player_receivable', 1, NULL, TRUE, 'Player debt from a chargeback, a post-credit refund or a casino rollback of spent money. Negative = owed. Deposits repay it first.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (10, 'player_bonus_winnings', 1, 6, FALSE, 'Real winnings held by a live casino bonus: the player''s money, playable, not withdrawable until the bonus settles.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (20, 'bonus_wager_required', 1, 6, TRUE, 'Wagering requirement (WAGER unit). Opened at activation at -requirement.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (21, 'bonus_wagered', 1, 6, FALSE, 'Wagering done so far (WAGER unit). Requirement met when it reaches the requirement.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (22, 'bonus_wager_source', 2, NULL, TRUE, 'Counterpart of wagering requirements and contributions (WAGER unit).');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (23, 'bonus_allowance', 1, 6, FALSE, 'What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (ALLOWANCE unit). Closed when the bonus is cancelled.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (24, 'bonus_control_source', 2, NULL, TRUE, 'Counterpart of bonus allowances and live-bonus slots (ALLOWANCE and SLOT units).');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (25, 'bonus_live_slot', 1, NULL, FALSE, '1 while the player has a live casino bonus in the currency (SLOT unit): one at a time per currency.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (26, 'bonus_live', 1, 6, FALSE, '1 while this casino bonus is live (SLOT unit); closed when it settles.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (27, 'player_rake_points', 1, NULL, FALSE, 'The player''s participation rake, exact (RAKE_POINTS unit: millionths of a minor unit). Only grows; rakeback, deposit and referral bonuses read it and pay money rounded once.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (28, 'rake_points_issuer', 2, 7, TRUE, 'Counterpart of rake attribution (RAKE_POINTS unit): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (30, 'tournament_pool', 4, 3, FALSE, 'Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (31, 'tournament_chip_issuer', 4, 3, TRUE, 'Issues a tournament''s chips (TournamentChips unit): minus the chips in play. Must be 0 when the tournament closes.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (40, 'house_rake', 2, 7, FALSE, 'Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (41, 'house_fee_income', 2, 7, TRUE, 'Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee). Negative only after refunds.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (42, 'house_confiscation', 2, NULL, FALSE, 'Money taken from a player for good by the dedicated confiscation reason.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (43, 'house_bonus_forfeit', 2, NULL, FALSE, 'Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (50, 'house_bonus_expense', 2, 5, TRUE, 'Every promotional credit, per campaign.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (51, 'house_rakeback_expense', 2, NULL, TRUE, 'Rakeback returned to players.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (52, 'house_payroll_expense', 2, NULL, TRUE, 'Money paid to people for work, credited to their game balance.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (53, 'house_compensation_expense', 2, NULL, TRUE, 'Money paid to make good a problem the house caused.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (54, 'house_overlay_expense', 2, NULL, TRUE, 'Tournament overlay: the house tops up a guaranteed prize pool.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (55, 'house_psp_fee_expense', 2, 4, TRUE, 'Payment-provider fees the house absorbs.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (56, 'house_bad_debt_expense', 2, NULL, TRUE, 'Player debt the house writes off.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (57, 'house_managed_float', 2, NULL, TRUE, 'Source and sink of money for house-managed players.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (70, 'provider_clearing', 3, 4, TRUE, 'Money in transit with a payment provider; must match its settlement reports.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (71, 'casino_aggregator_clearing', 3, 4, TRUE, 'Money in transit with a casino aggregator (net casino result, GGR).');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (72, 'tax_payable', 3, 9, FALSE, 'Country tax we withhold from players and owe to a tax authority.');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (73, 'fx_position', 2, NULL, TRUE, 'Open currency exposure from conversions, one per currency (the unit).');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (74, 'manual_adjustment', 2, NULL, TRUE, 'Counterpart of manual balance edits by staff (actor and comment mandatory).');
INSERT INTO ledger_account_type (id, code, owner_kind_id, ref_kind_id, allow_negative, notes) VALUES (75, 'migration_opening', 2, NULL, TRUE, 'Counterpart of balances that come from outside the ledger''s history: cut-over openings, presaved balances, starting grants.');

-- migrate:down
DELETE FROM ledger_account_type;
DELETE FROM ledger_link_kind;
DELETE FROM ledger_ref_kind;
DELETE FROM ledger_owner_kind;
