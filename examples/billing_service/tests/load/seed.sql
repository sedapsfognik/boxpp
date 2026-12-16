-- What the load test needs in billing's database beyond its migrations' seed, applied once by the
-- migrations' owner after them (run.sh, local.sh). Idempotent.
--
-- Every provider's deposit is requested in the base currency (USD) and converted by billing, and the
-- deposit limit check reads the hints of (psp, the request's currency). The migrations seed Payplace's
-- hints in UAH only (today's rows), so a USD deposit through Payplace IBAN or Apple/Google Pay is refused
-- (503: no hints row). These USD rows are the load test's, not production's: whether Payplace should get
-- them for real is an open question (docs/HANDOVER.md, Q7).

INSERT INTO hints_per_currency_per_psp
  (psp_id, currency_id, min_deposit, max_deposit, default_deposit, deposit_hints, withdrawal_steps, max_withdrawal, default_withdrawal, withdrawal_hints) VALUES
  (18, 840, 1000, 1000000, 5000, '[2000,5000,10000]', '[1000]', 1000000, 2000, '[2000,5000,10000]'),
  (20, 840, 1000, 1000000, 5000, '[2000,5000,10000]', '[1]', 1, 0, '[]')
ON CONFLICT DO NOTHING;
