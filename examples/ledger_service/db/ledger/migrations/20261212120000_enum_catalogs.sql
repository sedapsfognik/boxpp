-- A catalog table for every enum the journal stores, like ledger_account_type and the other chart
-- catalogs: an enum column is a foreign key to its table, so the database refuses a number the
-- spec doesn't define and names every number it holds. The rows are the YAML enums
-- (protocol/spec/enums), generated into the next migration; nothing here lists a value.

-- migrate:up
CREATE TABLE ledger_account_status (
  id    INTEGER     PRIMARY KEY,   -- AccountStatus.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_journal_template (
  id    INTEGER     PRIMARY KEY,   -- JournalTemplate.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_reason (
  id    INTEGER     PRIMARY KEY,   -- UpdateBalanceReason.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_money_type (
  id    INTEGER     PRIMARY KEY,   -- MoneyType.yaml
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE ledger_currency (
  id    INTEGER     PRIMARY KEY,   -- Currency.yaml (ISO 4217 numeric, and the ledger's own)
  code  VARCHAR(64) NOT NULL UNIQUE
);

-- migrate:down
DROP TABLE ledger_currency;
DROP TABLE ledger_money_type;
DROP TABLE ledger_reason;
DROP TABLE ledger_journal_template;
DROP TABLE ledger_account_status;
