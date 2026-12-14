-- House accounts a player's posting books to are sharded (docs/2-catalogue.md, "Shards"): their
-- account types take a Shard ref, and the one account each had (ref '') becomes shard 0, which keeps
-- its balance and counts in the type's sum. The seed migration already creates the new ref types, so
-- a new database has nothing to change here.
-- bonus_control_source (24), house_confiscation (42), house_bonus_forfeit (43),
-- house_rakeback_expense (51), house_payroll_expense (52), house_compensation_expense (53),
-- house_overlay_expense (54), house_bad_debt_expense (56), house_managed_float (57),
-- house_fx_position (73), house_manual_adjustment (74), house_opening_balance (75).

-- migrate:up
UPDATE ledger_account_type SET ref_type_id = 7
 WHERE id IN (24, 42, 43, 51, 52, 53, 54, 56, 57, 73, 74, 75) AND ref_type_id IS NULL;
UPDATE ledger_account SET ref = '0'
 WHERE type_id IN (24, 42, 43, 51, 52, 53, 54, 56, 57, 73, 74, 75) AND ref = '';

-- migrate:down
-- Shards can't merge back into one account per type: rolling back leaves the accounts as they are.
