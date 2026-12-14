-- The providers as account_service's migrations leave them (V1.028-V1.346, reconstructed in
-- docs/source-notes/00-core-deposit-flow.md §4.1). The data move (docs/HANDOVER.md) overwrites them from
-- production; this seed makes a fresh database look like it. Currencies are the ledger's ISO numbers
-- (today: EUR 2, USD 3, UAH 6, BRL 10, ARS 11, USDT 12, GBP 1).

-- migrate:up
INSERT INTO payment_provider (id, name, currency_id, deposit_fee_ratio, deposit_fee_cents, withdrawal_fee_ratio, withdrawal_fee_cents, active, archived_at) VALUES
  (1,  'Skrill',          840,  NULL,  0,  NULL,  0,   FALSE, now()),
  (2,  'MuchBetter',      840,  NULL,  0,  NULL,  0,   FALSE, now()),
  (3,  'Neteller',        840,  NULL,  0,  NULL,  0,   FALSE, now()),
  (4,  'Paysoft',         840,  NULL,  0,  NULL,  0,   FALSE, now()),
  (5,  'InterKassa',      980,  0.07,  0,  0.02,  0,   FALSE, now()),
  (6,  'Test',            826,  NULL,  0,  NULL,  0,   TRUE,  NULL),
  (7,  'Internal',        980,  0,     0,  0,     0,   FALSE, NULL),
  (8,  'GumBallPay',      840,  NULL,  0,  NULL,  0,   FALSE, now()),
  (9,  'P2Pay',           980,  0.08,  0,  NULL,  0,   TRUE,  NULL),
  (10, 'Kvitum',          980,  0.09,  0,  NULL,  0,   FALSE, now()),
  (11, 'MonoFop',         840,  0.02,  0,  NULL,  0,   FALSE, now()),
  (12, 'InternalCrypto',  840,  NULL,  0,  NULL,  100, FALSE, now()),
  (13, 'FourBill',        986,  0.03,  0,  0.03,  0,   TRUE,  NULL),
  (14, 'UnityFinance',    978,  0.08,  35, NULL,  0,   FALSE, now()),
  (15, 'InsideEx',        32,   0.07,  0,  0.035, 0,   FALSE, now()),
  (16, 'Payplay',         2004, 0.009, 0,  NULL,  100, TRUE,  NULL),
  (17, 'FourBillARS',     32,   0.07,  0,  0.035, 0,   TRUE,  NULL),
  (18, 'PayplaceIban',    980,  0,     0,  0,     0,   TRUE,  NULL),
  (19, 'PayplaceCard',    980,  0,     0,  0,     0,   FALSE, now()),
  (20, 'PayplaceAppleGooglePay', 980, 0, 0, 0,    0,   TRUE,  NULL);

-- Ukraine (233): the providers it sees, and its withdrawal taxes in UAH.
INSERT INTO payment_provider_per_country (psp_id, country_id) VALUES
  (12, 11), (12, 32), (12, 239), (12, 116), (13, 32), (15, 11), (16, 11), (16, 32), (16, 116), (16, 239),
  (17, 11), (17, 239), (17, 116), (18, 233), (19, 233), (20, 233);

INSERT INTO country_tax (country_id, currency_id, tax_type_id, ratio) VALUES
  (233, 980, 1, 0.18),
  (233, 980, 2, 0.05);

INSERT INTO hints_per_currency_per_payment_provider
  (psp_id, currency_id, min_deposit, max_deposit, default_deposit, deposit_hints, withdrawal_steps, max_withdrawal, default_withdrawal, withdrawal_hints) VALUES
  (18, 980, 10000, 2999900, 100000, '[20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000]', '[10000]', 2999900, 100000, '[20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000]'),
  (20, 980, 10000, 2999900, 100000, '[20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000]', '[1]', 1, 0, '[]');

-- migrate:down
DELETE FROM hints_per_currency_per_payment_provider;
DELETE FROM country_tax;
DELETE FROM payment_provider_per_country;
DELETE FROM payment_provider;
