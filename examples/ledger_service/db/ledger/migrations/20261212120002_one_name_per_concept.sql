-- One name per concept, and every enum column a foreign key to its catalog table.
--
--   a column referencing another row or a catalog row is <what>_id, named from its own table's point
--   of view (ledger_account.type_id, not account_type_id)
--   the protocol's fields carry the same names, so a row reads straight into its model
--
-- The status values were text; the one conversion below maps them to AccountStatus's numbers.

-- migrate:up
ALTER TABLE ledger_account RENAME COLUMN money_type TO money_type_id;
ALTER TABLE ledger_account ALTER COLUMN money_type_id TYPE INTEGER;
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_money_type_id_fkey FOREIGN KEY (money_type_id) REFERENCES ledger_money_type (id);

ALTER TABLE ledger_account RENAME COLUMN currency TO currency_id;
ALTER TABLE ledger_account ALTER COLUMN currency_id TYPE INTEGER;
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_currency_id_fkey FOREIGN KEY (currency_id) REFERENCES ledger_currency (id);

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_status_check;
ALTER TABLE ledger_account ALTER COLUMN status DROP DEFAULT;
ALTER TABLE ledger_account ALTER COLUMN status TYPE INTEGER USING (CASE status WHEN 'open' THEN 1 WHEN 'closed' THEN 2 END);
ALTER TABLE ledger_account RENAME COLUMN status TO status_id;
ALTER TABLE ledger_account ALTER COLUMN status_id SET DEFAULT 1; -- AccountStatus Open
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_status_id_fkey FOREIGN KEY (status_id) REFERENCES ledger_account_status (id);

ALTER TABLE ledger_journal_entry ALTER COLUMN reason_id TYPE INTEGER;
ALTER TABLE ledger_journal_entry ADD CONSTRAINT ledger_journal_entry_template_id_fkey FOREIGN KEY (template_id) REFERENCES ledger_journal_template (id);
ALTER TABLE ledger_journal_entry ADD CONSTRAINT ledger_journal_entry_reason_id_fkey FOREIGN KEY (reason_id) REFERENCES ledger_reason (id);

ALTER TABLE ledger_journal_entry_link RENAME COLUMN link_type_id TO type_id;
ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_link_type_id_fkey TO ledger_journal_entry_link_type_id_fkey;

-- migrate:down
ALTER TABLE ledger_journal_entry_link RENAME CONSTRAINT ledger_journal_entry_link_type_id_fkey TO ledger_journal_entry_link_link_type_id_fkey;
ALTER TABLE ledger_journal_entry_link RENAME COLUMN type_id TO link_type_id;

ALTER TABLE ledger_journal_entry DROP CONSTRAINT ledger_journal_entry_reason_id_fkey;
ALTER TABLE ledger_journal_entry DROP CONSTRAINT ledger_journal_entry_template_id_fkey;
ALTER TABLE ledger_journal_entry ALTER COLUMN reason_id TYPE BIGINT;

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_status_id_fkey;
ALTER TABLE ledger_account ALTER COLUMN status_id DROP DEFAULT;
ALTER TABLE ledger_account RENAME COLUMN status_id TO status;
ALTER TABLE ledger_account ALTER COLUMN status TYPE VARCHAR(8) USING (CASE status WHEN 1 THEN 'open' WHEN 2 THEN 'closed' END);
ALTER TABLE ledger_account ALTER COLUMN status SET DEFAULT 'open';
ALTER TABLE ledger_account ADD CONSTRAINT ledger_account_status_check CHECK (status IN ('open', 'closed'));

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_currency_id_fkey;
ALTER TABLE ledger_account ALTER COLUMN currency_id TYPE BIGINT;
ALTER TABLE ledger_account RENAME COLUMN currency_id TO currency;

ALTER TABLE ledger_account DROP CONSTRAINT ledger_account_money_type_id_fkey;
ALTER TABLE ledger_account ALTER COLUMN money_type_id TYPE BIGINT;
ALTER TABLE ledger_account RENAME COLUMN money_type_id TO money_type;
