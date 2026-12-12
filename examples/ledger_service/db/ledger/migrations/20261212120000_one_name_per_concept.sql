-- One name per concept: every column the protocol also has takes the protocol's name, so a row reads
-- straight into its model (protocol/spec/models/storage) with no mapping code.
--
--   a reference to another row is <thing>_id   (entry_id, reverses_entry_id)
--   an enum column is named for what it says   (account_type, journal_template, reason, link_type)
--   an enum is stored as its number            (status: AccountStatus, 1 open, 2 closed)
--
-- The chart's catalog tables (ledger_account_type and the others) keep their columns: the protocol
-- doesn't have them, and the seed migration is generated against them.

-- migrate:up
ALTER TABLE ledger_account RENAME COLUMN type_id TO account_type;
ALTER TABLE ledger_account RENAME CONSTRAINT ledger_account_type_id_fkey TO ledger_account_account_type_fkey;

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_status_check;
ALTER TABLE ledger_account ALTER COLUMN status DROP DEFAULT;
ALTER TABLE ledger_account ALTER COLUMN status TYPE INTEGER USING (CASE status WHEN 'open' THEN 1 WHEN 'closed' THEN 2 END);
ALTER TABLE ledger_account ALTER COLUMN status SET DEFAULT 1;
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_status_check CHECK (status IN (1, 2)); -- AccountStatus.yaml

ALTER TABLE ledger_journal_entry RENAME COLUMN template_id TO journal_template;
ALTER TABLE ledger_journal_entry RENAME COLUMN reason_id TO reason;
ALTER TABLE ledger_journal_entry RENAME COLUMN reverses_journal_entry_id TO reverses_entry_id;
ALTER TABLE ledger_journal_entry RENAME CONSTRAINT ledger_journal_entry_reverses_journal_entry_id_fkey TO ledger_journal_entry_reverses_entry_id_fkey;
ALTER TABLE ledger_journal_entry RENAME CONSTRAINT ledger_journal_entry_reverses_journal_entry_id_key TO ledger_journal_entry_reverses_entry_id_key;

ALTER TABLE ledger_journal_entry_link RENAME COLUMN journal_entry_id TO entry_id;
ALTER TABLE ledger_journal_entry_link RENAME COLUMN link_type_id TO link_type;
ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_journal_entry_id_fkey TO ledger_journal_entry_link_entry_id_fkey;
ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_link_type_id_fkey TO ledger_journal_entry_link_link_type_fkey;

ALTER TABLE ledger_transfer RENAME COLUMN journal_entry_id TO entry_id;
ALTER TABLE ledger_transfer RENAME CONSTRAINT ledger_transfer_journal_entry_id_fkey TO ledger_transfer_entry_id_fkey;

ALTER TABLE ledger_posting RENAME COLUMN journal_entry_id TO entry_id;
ALTER TABLE ledger_posting RENAME CONSTRAINT ledger_posting_journal_entry_id_fkey TO ledger_posting_entry_id_fkey;
ALTER INDEX idx_ledger_posting_journal RENAME TO idx_ledger_posting_entry;

-- migrate:down
ALTER INDEX idx_ledger_posting_entry RENAME TO idx_ledger_posting_journal;
ALTER TABLE ledger_posting RENAME CONSTRAINT ledger_posting_entry_id_fkey TO ledger_posting_journal_entry_id_fkey;
ALTER TABLE ledger_posting RENAME COLUMN entry_id TO journal_entry_id;

ALTER TABLE ledger_transfer RENAME CONSTRAINT ledger_transfer_entry_id_fkey TO ledger_transfer_journal_entry_id_fkey;
ALTER TABLE ledger_transfer RENAME COLUMN entry_id TO journal_entry_id;

ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_link_type_fkey TO ledger_journal_entry_link_link_type_id_fkey;
ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_entry_id_fkey TO ledger_journal_entry_link_journal_entry_id_fkey;
ALTER TABLE ledger_journal_entry_link RENAME COLUMN link_type TO link_type_id;
ALTER TABLE ledger_journal_entry_link RENAME COLUMN entry_id TO journal_entry_id;

ALTER TABLE ledger_journal_entry RENAME CONSTRAINT ledger_journal_entry_reverses_entry_id_key TO ledger_journal_entry_reverses_journal_entry_id_key;
ALTER TABLE ledger_journal_entry RENAME CONSTRAINT ledger_journal_entry_reverses_entry_id_fkey TO ledger_journal_entry_reverses_journal_entry_id_fkey;
ALTER TABLE ledger_journal_entry RENAME COLUMN reverses_entry_id TO reverses_journal_entry_id;
ALTER TABLE ledger_journal_entry RENAME COLUMN reason TO reason_id;
ALTER TABLE ledger_journal_entry RENAME COLUMN journal_template TO template_id;

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_status_check;
ALTER TABLE ledger_account ALTER COLUMN status DROP DEFAULT;
ALTER TABLE ledger_account ALTER COLUMN status TYPE VARCHAR(8) USING (CASE status WHEN 1 THEN 'open' WHEN 2 THEN 'closed' END);
ALTER TABLE ledger_account ALTER COLUMN status SET DEFAULT 'open';
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_status_check CHECK (status IN ('open', 'closed'));

ALTER TABLE ledger_account RENAME CONSTRAINT ledger_account_account_type_fkey TO ledger_account_type_id_fkey;
ALTER TABLE ledger_account RENAME COLUMN account_type TO type_id;
