-- The ledger's core schema (PostgreSQL). Game-agnostic: everything domain-specific (account
-- types, account ref types, link types) is seed data owned by the operation modules, see the next migration.
--
-- Ids of the catalog tables are the C++ catalog's (ledger/src/operations/chart.cpp); row ids of
-- accounts, entries, transfers and postings are the database's. Amounts are signed minor units
-- (BIGINT), never floating point. Text compares exactly (PostgreSQL's equality is byte-wise), so
-- refs and idempotency keys that differ only in case or trailing spaces are different.

-- migrate:up
CREATE TABLE ledger_owner_type (
  id            INTEGER     PRIMARY KEY,
  code          VARCHAR(32) NOT NULL UNIQUE,
  has_owner_id  BOOLEAN     NOT NULL                -- player: yes (owner_id = player id); house: no (owner_id = 0)
);

CREATE TABLE ledger_account_ref_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE ledger_link_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE ledger_account_type (
  id             INTEGER       PRIMARY KEY,
  code           VARCHAR(64)   NOT NULL UNIQUE,
  owner_type_id  INTEGER       NOT NULL REFERENCES ledger_owner_type (id),
  ref_type_id    INTEGER       NULL REFERENCES ledger_account_ref_type (id),   -- NULL: the type takes no ref
  allow_negative BOOLEAN       NOT NULL DEFAULT FALSE,
  notes          VARCHAR(1024) NOT NULL
);

CREATE TABLE ledger_account (
  id          BIGSERIAL   PRIMARY KEY,
  type_id     INTEGER     NOT NULL REFERENCES ledger_account_type (id),
  owner_id    BIGINT      NOT NULL DEFAULT 0,
  money_type  BIGINT      NOT NULL,
  currency    BIGINT      NOT NULL,
  ref         VARCHAR(64) NOT NULL DEFAULT '',
  balance     BIGINT      NOT NULL DEFAULT 0,
  seq         BIGINT      NOT NULL DEFAULT 0,
  status      VARCHAR(8)  NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'closed')),
  created_at  TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  closed_at   TIMESTAMPTZ(6) NULL,
  CONSTRAINT uq_ledger_account UNIQUE (type_id, owner_id, money_type, currency, ref)
);
CREATE INDEX idx_ledger_account_owner ON ledger_account (owner_id, type_id);

CREATE TABLE ledger_journal_entry (
  id                        BIGSERIAL     PRIMARY KEY,
  operation_id               INTEGER       NOT NULL,
  operation_version          INTEGER       NOT NULL,
  reason_id                 BIGINT        NOT NULL,
  service                   VARCHAR(32)   NOT NULL,
  idempotency_key           VARCHAR(128)  NULL UNIQUE,
  request_hash              VARCHAR(16)   NOT NULL,     -- same key + different request = IdempotencyConflict
  metadata                  JSONB         NULL,
  reverses_journal_entry_id BIGINT        NULL UNIQUE REFERENCES ledger_journal_entry (id),
  actor                     VARCHAR(64)   NULL,
  comment                   VARCHAR(1024) NULL,
  created_at                TIMESTAMPTZ(6) NOT NULL DEFAULT now()
);
CREATE INDEX idx_ledger_journal_entry_created ON ledger_journal_entry (created_at);

CREATE TABLE ledger_journal_entry_link (
  journal_entry_id BIGINT       NOT NULL REFERENCES ledger_journal_entry (id),
  link_type_id     INTEGER      NOT NULL REFERENCES ledger_link_type (id),
  ref              VARCHAR(128) NOT NULL,
  PRIMARY KEY (journal_entry_id, link_type_id, ref)
);
CREATE INDEX idx_ledger_link_lookup ON ledger_journal_entry_link (link_type_id, ref);

CREATE TABLE ledger_transfer (
  id               BIGSERIAL   PRIMARY KEY,
  journal_entry_id BIGINT      NOT NULL REFERENCES ledger_journal_entry (id),
  from_account_id  BIGINT      NOT NULL REFERENCES ledger_account (id),
  to_account_id    BIGINT      NOT NULL REFERENCES ledger_account (id),
  amount           BIGINT      NOT NULL CHECK (amount > 0),
  group_ref        VARCHAR(32) NULL,
  created_at       TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  CONSTRAINT ck_ledger_transfer_distinct CHECK (from_account_id <> to_account_id)
);
CREATE INDEX idx_ledger_transfer_entry ON ledger_transfer (journal_entry_id);
CREATE INDEX idx_ledger_transfer_from ON ledger_transfer (from_account_id, created_at);
CREATE INDEX idx_ledger_transfer_to ON ledger_transfer (to_account_id, created_at);

CREATE TABLE ledger_posting (
  id               BIGSERIAL PRIMARY KEY,
  journal_entry_id BIGINT    NOT NULL REFERENCES ledger_journal_entry (id),
  transfer_id      BIGINT    NOT NULL REFERENCES ledger_transfer (id),
  account_id       BIGINT    NOT NULL REFERENCES ledger_account (id),
  seq              BIGINT    NOT NULL,
  amount           BIGINT    NOT NULL CHECK (amount <> 0),
  balance_after    BIGINT    NOT NULL,
  created_at       TIMESTAMPTZ(6) NOT NULL DEFAULT now(),
  CONSTRAINT uq_ledger_posting_account_seq UNIQUE (account_id, seq)
);
CREATE INDEX idx_ledger_posting_journal ON ledger_posting (journal_entry_id);
CREATE INDEX idx_ledger_posting_transfer ON ledger_posting (transfer_id);

CREATE TABLE ledger_reconciliation_checkpoint (
  account_id       BIGINT PRIMARY KEY REFERENCES ledger_account (id),
  verified_seq     BIGINT NOT NULL,
  verified_balance BIGINT NOT NULL,
  verified_at      TIMESTAMPTZ(6) NOT NULL DEFAULT now()
);

-- Append-only: journal entries, links, transfers and postings never change (invariant I6).
-- Defence in depth on top of the grants (INSERT, SELECT only).
CREATE FUNCTION ledger_append_only() RETURNS trigger LANGUAGE plpgsql AS $$
BEGIN
  RAISE EXCEPTION '% is append-only', TG_TABLE_NAME;
END
$$;

CREATE TRIGGER trg_ledger_journal_entry_append_only BEFORE UPDATE OR DELETE ON ledger_journal_entry
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_link_append_only BEFORE UPDATE OR DELETE ON ledger_journal_entry_link
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_transfer_append_only BEFORE UPDATE OR DELETE ON ledger_transfer
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();
CREATE TRIGGER trg_ledger_posting_append_only BEFORE UPDATE OR DELETE ON ledger_posting
  FOR EACH ROW EXECUTE FUNCTION ledger_append_only();

-- migrate:down
DROP TABLE ledger_reconciliation_checkpoint;
DROP TABLE ledger_posting;
DROP TABLE ledger_transfer;
DROP TABLE ledger_journal_entry_link;
DROP TABLE ledger_journal_entry;
DROP TABLE ledger_account;
DROP TABLE ledger_account_type;
DROP TABLE ledger_link_type;
DROP TABLE ledger_account_ref_type;
DROP TABLE ledger_owner_type;
DROP FUNCTION ledger_append_only();
