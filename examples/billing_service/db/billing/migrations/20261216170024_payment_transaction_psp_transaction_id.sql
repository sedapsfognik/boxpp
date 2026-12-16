-- migrate:up
-- A provider's webhook finds its payment by the provider's transaction id (BillingTx::latestRowByPspTxId,
-- newest row first). Without an index every webhook scanned the whole append-only table: 14.7 ms at ~200k
-- rows on staging's load test, growing with the table.
CREATE INDEX payment_transaction_psp_transaction ON payment_transaction (psp_transaction_id, id)
  WHERE psp_transaction_id IS NOT NULL;

-- migrate:down
DROP INDEX payment_transaction_psp_transaction;
