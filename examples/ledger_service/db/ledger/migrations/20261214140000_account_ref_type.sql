-- What an account's ref names is its account ref type: the catalog table ledger_ref_type is
-- ledger_account_ref_type (the enum RefType became AccountRefType; a link's ref has its own
-- LinkType). The earlier migrations already create the new name, so a new database has nothing to
-- do here; this renames it in a database migrated before. ledger_account_type.ref_type_id keeps its
-- name (a column is named from its own table's point of view) and its rows stay.

-- migrate:up
DO $$
BEGIN
  IF to_regclass('public.ledger_ref_type') IS NOT NULL THEN
    ALTER TABLE ledger_ref_type RENAME TO ledger_account_ref_type;
    ALTER TABLE ledger_account_ref_type RENAME CONSTRAINT ledger_ref_type_pkey TO ledger_account_ref_type_pkey;
    ALTER TABLE ledger_account_ref_type RENAME CONSTRAINT ledger_ref_type_code_key TO ledger_account_ref_type_code_key;
  END IF;
END
$$;

-- migrate:down
-- The earlier migrations create the new name: rolling back keeps it.
