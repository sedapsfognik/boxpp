-- The hints rows the ported providers need to take a payment (each provider refuses, as today, unless
-- its processing currency has a row): today's values, reconstructed from account_service's migrations
-- by each provider's port (docs/requests/*.md, docs/source-notes/*.md). The data move overwrites them
-- from production. TODO(billing): verify against production; rows whose hint lists today's migrations
-- abbreviate are shortened here.

-- migrate:up
INSERT INTO hints_per_currency_per_payment_provider
  (psp_id, currency_id, min_deposit, max_deposit, default_deposit, deposit_hints, withdrawal_steps, max_withdrawal, default_withdrawal, withdrawal_hints) VALUES
  -- InterKassa (V1.211, V1.245, V1.247, V1.249, V1.250)
  (5,  840,  800,   78800,     800,   '[800,1000,1500,2000,2500,5000]', '[2000]', 50000, 2000, '[2000,3000,4000,5000,10000,20000]'),
  (5,  980,  30000, 2999900,   0,     '[0]', '[0]', 0, 0, '[0]'),
  -- P2Pay (V1.211, V1.245, V1.249, V1.284)
  (9,  840,  1100,  79000,     1100,  '[1100,1500,2000,3000,5000,10000]', '[500]', 39000, 500, '[500,1000,2500,5000,10000]'),
  (9,  980,  50000, 100000,    0,     '[0]', '[0]', 0, 0, '[0]'),
  -- Kvitum (V1.211, V1.245, V1.249)
  (10, 840,  900,   110000,    900,   '[900,1200,1500,2000,2500,5000]', '[0]', 0, 500, '[]'),
  (10, 980,  20000, 2999900,   0,     '[0]', '[0]', 0, 0, '[0]'),
  -- FourBill Pix (V1.259-V1.278)
  (13, 840,  200,   860000,    500,   '[200,500,1000,2500,5000,10000]', '[500]', 860000, 1500, '[500,1500,3000,5000,10000,20000]'),
  (13, 986,  1,     500000,    1,     '[]', '[1]', 5000000, 1, '[]'),
  -- UnityFinance (V1.283)
  (14, 978,  100,   100000,    100,   '[100,200,500,1000,2000,5000]', '[0]', 0, 0, '[]'),
  (14, 840,  200,   110000,    200,   '[200,500,1000,2500,5000,10000,20000,25000,30000,40000,50000,60000,70000,80000,90000,100000]', '[0]', 0, 0, '[]'),
  -- InsideEx (V1.287)
  (15, 840,  200,   860000,    200,   '[200,500,1000,2500,5000,10000,20000,25000,30000,40000,50000,60000,70000,80000,90000,100000]', '[500]', 860000, 1500, '[500,1500,3000,5000,10000,20000]'),
  (15, 32,   1,     500000,    1,     '[]', '[1]', 5000000, 1, '[]'),
  -- Payplay (V1.297; the USD default below its minimum is today's bug 18)
  (16, 2004, 500,   999999999, 500,   '[]', '[1000]', 999999999, 1000, '[]'),
  (16, 840,  600,   999999999, 500,   '[600,1000,2500,5000,10000,20000]', '[2000]', 999999999, 2000, '[2000,3000,5000,7500,10000,20000]'),
  -- FourBill Mercado Pago (V1.304)
  (17, 32,   1000,  1500000,   1000,  '[]', '[10000]', 1500000, 10000, '[]'),
  (17, 840,  100,   1000000,   100,   '[100,500,1000,2500,5000,10000]', '[2000]', 999999999, 2000, '[2000,3000,5000,10000,20000]');

-- migrate:down
DELETE FROM hints_per_currency_per_payment_provider WHERE psp_id IN (5, 9, 10, 13, 14, 15, 16, 17);
