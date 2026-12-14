-- Generated from ledger::chart::standardCatalog() (ledger/src/operations/chart.cpp) by
-- ledger::chart::chartNotesSql(). Do not edit by hand: a test fails when this file and the C++ catalog
-- differ. Regenerate with ledger_seed_sql --notes. Brings every account type's notes to the chart's
-- words, in a database seeded with older ones (20261205100001 seeds the current words).

-- migrate:up
UPDATE ledger_account_type SET notes = 'Spendable and withdrawable money. Every credit to a player ends here unless it is locked.' WHERE id = 1;
UPDATE ledger_account_type SET notes = 'Buy-in reserved while the player waits for a seat. Closed when the entry ends.' WHERE id = 2;
UPDATE ledger_account_type SET notes = 'Money brought into a game session and not yet taken out. Poker: chips on a table as of the last finished hand.' WHERE id = 3;
UPDATE ledger_account_type SET notes = 'Money the player asked to withdraw, not yet paid out.' WHERE id = 4;
UPDATE ledger_account_type SET notes = 'Withdrawal declined by PRM: still the player''s money, not playable or withdrawable. Terminal.' WHERE id = 5;
UPDATE ledger_account_type SET notes = 'Deposit received from the provider but held for PRM review.' WHERE id = 6;
UPDATE ledger_account_type SET notes = 'The qualifying deposit a casino bonus locks: keyed by the deposit''s uuid until the bonus activates, then by the bonus. Playable, not withdrawable.' WHERE id = 8;
UPDATE ledger_account_type SET notes = 'Player debt from a chargeback, a refund after credit or a casino rollback of spent money. Negative = owed. Deposits repay it first.' WHERE id = 9;
UPDATE ledger_account_type SET notes = 'Real winnings held by a live casino bonus: the player''s money, playable, not withdrawable until the bonus settles.' WHERE id = 10;
UPDATE ledger_account_type SET notes = 'What a casino bonus may still pay into real money: its cash-out cap minus what it delivered (money type Allowance). Closed when the bonus is cancelled.' WHERE id = 23;
UPDATE ledger_account_type SET notes = 'Counterpart of bonus allowances and live-bonus slots (money types Allowance and BonusSlot).' WHERE id = 24;
UPDATE ledger_account_type SET notes = '1 while the player has a live casino bonus in the currency (money type BonusSlot): one at a time per currency.' WHERE id = 25;
UPDATE ledger_account_type SET notes = '1 while this casino bonus is live (money type BonusSlot); closed when it settles.' WHERE id = 26;
UPDATE ledger_account_type SET notes = 'The player''s participation rake, exact (a RakePoints money type: millionths of a minor unit). A counter, not money: the rake itself is in house_rake. Only grows; rakeback, deposit and referral bonuses read it and pay money rounded once.' WHERE id = 27;
UPDATE ledger_account_type SET notes = 'Counterpart of rake attribution (a RakePoints money type): minus every point issued, i.e. minus house_rake x 1,000,000. Sharded.' WHERE id = 28;
UPDATE ledger_account_type SET notes = 'Prize pool held for the participants (a liability, not house income). Must be 0 when the tournament closes.' WHERE id = 30;
UPDATE ledger_account_type SET notes = 'Issues a tournament''s chips (money type TournamentChips): minus the chips in play. Must be 0 when the tournament closes.' WHERE id = 31;
UPDATE ledger_account_type SET notes = 'Commission from player-vs-player games (poker rake). Sharded; who paid is on each transfer.' WHERE id = 40;
UPDATE ledger_account_type SET notes = 'Fees the house charges and keeps, other than rake (tournament fee, withdrawal fee, a closed pool''s rest). Negative only after refunds.' WHERE id = 41;
UPDATE ledger_account_type SET notes = 'Money taken from players for good (FundsConfiscated).' WHERE id = 42;
UPDATE ledger_account_type SET notes = 'Bonus money the player loses: cancel, expiry, above the max-cashout cap, wins on a dead bonus.' WHERE id = 43;
UPDATE ledger_account_type SET notes = 'Every promotional credit, per campaign.' WHERE id = 50;
UPDATE ledger_account_type SET notes = 'Rakeback returned to players.' WHERE id = 51;
UPDATE ledger_account_type SET notes = 'Money paid to people for work, credited to their game balance.' WHERE id = 52;
UPDATE ledger_account_type SET notes = 'Money paid to make good a problem the house caused.' WHERE id = 53;
UPDATE ledger_account_type SET notes = 'Tournament overlay: the house tops up a guaranteed prize pool.' WHERE id = 54;
UPDATE ledger_account_type SET notes = 'Payment-provider fees the house absorbs.' WHERE id = 55;
UPDATE ledger_account_type SET notes = 'Player debt the house writes off.' WHERE id = 56;
UPDATE ledger_account_type SET notes = 'Source and sink of money for house-managed players.' WHERE id = 57;
UPDATE ledger_account_type SET notes = 'Money in transit with a payment provider; must match its settlement reports.' WHERE id = 70;
UPDATE ledger_account_type SET notes = 'Money in transit with a casino aggregator (net casino result, GGR).' WHERE id = 71;
UPDATE ledger_account_type SET notes = 'Country tax we withhold from players and owe to a tax authority.' WHERE id = 72;
UPDATE ledger_account_type SET notes = 'Open currency exposure from conversions, one per currency (its money config).' WHERE id = 73;
UPDATE ledger_account_type SET notes = 'Counterpart of manual balance edits by staff (actor and comment mandatory).' WHERE id = 74;
UPDATE ledger_account_type SET notes = 'Counterpart of balances that come from outside the ledger''s history: cut-over openings, presaved balances, starting grants.' WHERE id = 75;

-- migrate:down
-- The notes are documentation: rolling back keeps the current words.
