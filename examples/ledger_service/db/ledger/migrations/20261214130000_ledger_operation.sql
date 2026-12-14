-- A journal entry's operation: the catalog table ledger_journal_template is ledger_operation, and
-- ledger_journal_entry's template_id / template_version are operation_id / operation_version (the
-- enum JournalTemplate became LedgerOperation). The earlier migrations already create the new names,
-- so a new database has nothing to do here; this renames them in a database migrated before. The
-- numbers, the rows and their history stay.

-- migrate:up
DO $$
BEGIN
  IF to_regclass('public.ledger_journal_template') IS NOT NULL THEN
    ALTER TABLE ledger_journal_template RENAME TO ledger_operation;
    ALTER TABLE ledger_operation RENAME CONSTRAINT ledger_journal_template_pkey TO ledger_operation_pkey;
    ALTER TABLE ledger_operation RENAME CONSTRAINT ledger_journal_template_code_key TO ledger_operation_code_key;
  END IF;
  IF EXISTS (SELECT 1 FROM information_schema.columns WHERE table_name = 'ledger_journal_entry' AND column_name = 'template_id') THEN
    ALTER TABLE ledger_journal_entry RENAME COLUMN template_id TO operation_id;
    ALTER TABLE ledger_journal_entry RENAME COLUMN template_version TO operation_version;
    ALTER TABLE ledger_journal_entry RENAME CONSTRAINT ledger_journal_entry_template_id_fkey TO ledger_journal_entry_operation_id_fkey;
  END IF;
END
$$;

-- migrate:down
-- The earlier migrations create the new names: rolling back keeps them.
