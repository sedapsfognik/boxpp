-- Account type 70 is psp_clearing (it was provider_clearing): the payment service provider's
-- clearing account, named like house_psp_fee_expense. Only the code changes; the number, the
-- accounts and their history stay. A database seeded after the rename already has the new code.

-- migrate:up
UPDATE ledger_account_type SET code = 'psp_clearing' WHERE id = 70;

-- migrate:down
UPDATE ledger_account_type SET code = 'provider_clearing' WHERE id = 70;
