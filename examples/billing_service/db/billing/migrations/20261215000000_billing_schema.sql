-- billing's schema (PostgreSQL): account_service's payment tables (MySQL today), ported table for table so
-- the data migrates as it is (docs/HANDOVER.md, "Moving the data"). What changed, and why:
--   * uuids are VARCHAR(36), as today, and `transaction` is `payment_transaction` (payments only; account_service keeps its other rows), and it
--     is append-only for its history columns: a status is a new row, never an UPDATE (today's rule, now
--     enforced). Only fiscal_receipt_id may still be set later.
--   * every enum column is a foreign key to a catalog seeded from the spec's YAML (the next migration).
--   * currencies and money types are the ledger's numbers (ISO 4217); today's ids map in the data move.
--   * the two outboxes are new: billing can't book a balance in its own transaction any more
--     (docs/DESIGN.md §5).
-- Amounts are signed minor units (BIGINT), never floating point; fee and tax ratios are NUMERIC(12,8) (DOUBLE today; read as double).

-- migrate:up
CREATE TABLE currency (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE money_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE transaction_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE payment_resolution (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(64) NOT NULL UNIQUE
);

CREATE TABLE tax_type (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

CREATE TABLE payment_method_status (
  id    INTEGER     PRIMARY KEY,
  code  VARCHAR(32) NOT NULL UNIQUE
);

-- The providers: the id is the PaymentProvider enum value (the catalog of providers is this table).
CREATE TABLE payment_provider (
  id                     INTEGER          PRIMARY KEY,
  name                   VARCHAR(36)      NOT NULL,
  currency_id            INTEGER          NOT NULL REFERENCES currency (id),     -- the provider's settlement currency
  deposit_fee_ratio      NUMERIC(12,8)     NULL,
  deposit_fee_cents      BIGINT           NOT NULL DEFAULT 0,                    -- fixed, in the provider's currency
  withdrawal_fee_ratio   NUMERIC(12,8)     NULL,
  withdrawal_fee_cents   BIGINT           NOT NULL DEFAULT 0,
  logo_url               VARCHAR(4096)    NULL,                                 -- today `logo` NOT NULL DEFAULT ''; '' moves as NULL
  exposure_rule_applies  BOOLEAN          NOT NULL DEFAULT TRUE,
  active                 BOOLEAN          NOT NULL DEFAULT TRUE,
  created_at             TIMESTAMPTZ      NOT NULL DEFAULT now(),
  updated_at             TIMESTAMPTZ      NOT NULL DEFAULT now(),
  archived_at            TIMESTAMPTZ      NULL
);

-- What a provider allows in one of the players' currencies. Hint lists are JSON arrays of minor units.
CREATE TABLE hints_per_currency_per_payment_provider (
  psp_id  INTEGER  NOT NULL REFERENCES payment_provider (id),
  currency_id          INTEGER  NOT NULL REFERENCES currency (id),
  min_deposit          BIGINT   NOT NULL DEFAULT 0,
  max_deposit          BIGINT   NOT NULL DEFAULT 0,
  default_deposit      BIGINT   NOT NULL DEFAULT 0,
  deposit_hints        JSONB    NOT NULL DEFAULT '[]',
  withdrawal_steps     JSONB    NOT NULL DEFAULT '[]',
  max_withdrawal       BIGINT   NOT NULL DEFAULT 0,
  default_withdrawal   BIGINT   NOT NULL DEFAULT 0,
  withdrawal_hints     JSONB    NOT NULL DEFAULT '[]',
  PRIMARY KEY (currency_id, psp_id)
);

-- Which countries (the player's traffic country) see a provider.
CREATE TABLE payment_provider_per_country (
  psp_id  INTEGER     NOT NULL REFERENCES payment_provider (id),
  country_id           INTEGER     NOT NULL,                                    -- account_service's country id
  created_at           TIMESTAMPTZ NOT NULL DEFAULT now(),
  updated_at           TIMESTAMPTZ NOT NULL DEFAULT now(),
  archived_at          TIMESTAMPTZ NULL,
  PRIMARY KEY (psp_id, country_id)
);

-- A provider with any live row here is shown only to these players.
CREATE TABLE payment_provider_per_player (
  psp_id  INTEGER     NOT NULL REFERENCES payment_provider (id),
  player_id            BIGINT      NOT NULL,
  created_at           TIMESTAMPTZ NOT NULL DEFAULT now(),
  archived_at          TIMESTAMPTZ NULL,
  PRIMARY KEY (psp_id, player_id)
);

-- Taxes a country withholds from withdrawals, per currency. TODO(billing): today created_at and updated_at
-- have their ON UPDATE swapped (bug B38); here both are plain.
CREATE TABLE country_tax (
  country_id   INTEGER          NOT NULL,
  currency_id  INTEGER          NOT NULL REFERENCES currency (id),
  tax_type_id  INTEGER          NOT NULL REFERENCES tax_type (id),
  ratio        NUMERIC(12,8)     NOT NULL,
  created_at   TIMESTAMPTZ      NOT NULL DEFAULT now(),
  updated_at   TIMESTAMPTZ      NOT NULL DEFAULT now(),
  archived_at  TIMESTAMPTZ      NULL,
  PRIMARY KEY (country_id, tax_type_id)
);

CREATE TABLE player_payment_method (
  id                        BIGSERIAL     PRIMARY KEY,
  player_id                 BIGINT        NOT NULL,
  psp_id       INTEGER       NOT NULL REFERENCES payment_provider (id),
  data                      VARCHAR(1024) NOT NULL,
  payment_account           VARCHAR(255)  NOT NULL DEFAULT '',              -- a card mask or a full IBAN; '' when none
  payment_method_status_id  INTEGER       NOT NULL DEFAULT 1 REFERENCES payment_method_status (id),
  created_at                TIMESTAMPTZ   NOT NULL DEFAULT now(),
  updated_at                TIMESTAMPTZ   NOT NULL DEFAULT now(),
  UNIQUE (player_id, psp_id, payment_account)
);

-- The payments: a deposit or a withdrawal is a uuid with these rows, its status the latest row's type.
CREATE TABLE payment_transaction (
  id                               BIGSERIAL    PRIMARY KEY,
  uuid                             VARCHAR(36)  NOT NULL,
  player_id                        BIGINT       NOT NULL,
  type_id                          INTEGER      NOT NULL REFERENCES transaction_type (id),
  resolution_id                    INTEGER      NULL REFERENCES payment_resolution (id),
  money_type_id                    INTEGER      NOT NULL REFERENCES money_type (id),
  currency_id                      INTEGER      NOT NULL REFERENCES currency (id),
  amount                           BIGINT       NOT NULL,
  fee                              BIGINT       NOT NULL DEFAULT 0,
  country_tax                      BIGINT       NOT NULL DEFAULT 0,
  psp_id              INTEGER      NOT NULL REFERENCES payment_provider (id),
  player_payment_method_id         BIGINT       NULL REFERENCES player_payment_method (id),
  payment_provider_transaction_id  VARCHAR(255) NULL,
  request_to_payment_provider      TEXT         NULL,
  payment_provider_response        TEXT         NULL,
  commentary                       VARCHAR(4096) NULL,
  fiscal_receipt_id                VARCHAR(36)  NULL,
  created_at                       TIMESTAMPTZ  NOT NULL DEFAULT now()
);
CREATE INDEX payment_transaction_uuid ON payment_transaction (uuid, id);
CREATE INDEX payment_transaction_player ON payment_transaction (player_id, id);
CREATE INDEX payment_transaction_type_created ON payment_transaction (type_id, created_at);
CREATE INDEX payment_transaction_receipt ON payment_transaction (fiscal_receipt_id);

-- History is append-only: only a receipt id may be set afterwards (the fiscal processor's callback).
CREATE FUNCTION payment_transaction_append_only() RETURNS trigger
  LANGUAGE plpgsql
  AS $$
BEGIN
  IF TG_OP = 'DELETE' THEN
    RAISE EXCEPTION 'payment_transaction is append-only';
  END IF;
  IF (NEW.id, NEW.uuid, NEW.player_id, NEW.type_id, NEW.amount, NEW.fee, NEW.country_tax, NEW.psp_id)
     IS DISTINCT FROM
     (OLD.id, OLD.uuid, OLD.player_id, OLD.type_id, OLD.amount, OLD.fee, OLD.country_tax, OLD.psp_id) THEN
    RAISE EXCEPTION 'payment_transaction is append-only: only fiscal_receipt_id may change';
  END IF;
  RETURN NEW;
END
$$;
CREATE TRIGGER payment_transaction_append_only BEFORE UPDATE OR DELETE ON payment_transaction
  FOR EACH ROW EXECUTE FUNCTION payment_transaction_append_only();

-- Cards and IBANs KYC/AML verified (today's kyc_aml_card_status + kyc_aml_cards_data). TODO(billing): KYC is
-- account_service's; billing keeps the copy Payplace writes and withdrawals check, until KYC has an API.
CREATE TABLE kyc_aml_card (
  verification_id  VARCHAR(64)  PRIMARY KEY,
  player_id        BIGINT       NOT NULL,
  card_mask        VARCHAR(11)  NULL,
  iban_mask        VARCHAR(255) NULL,
  created_at       TIMESTAMPTZ  NOT NULL DEFAULT now(),
  archived_at      TIMESTAMPTZ  NULL
);
CREATE INDEX kyc_aml_card_player ON kyc_aml_card (player_id);

-- The ledger outbox (docs/DESIGN.md §5).
CREATE TABLE ledger_posting (
  id                BIGSERIAL    PRIMARY KEY,
  transaction_uuid  VARCHAR(36)  NOT NULL,
  call              VARCHAR(32)  NOT NULL,                     -- LedgerCall, by name
  body              TEXT         NOT NULL,
  status            VARCHAR(16)  NOT NULL DEFAULT 'Pending',   -- OutboxStatus, by name
  attempts          INTEGER      NOT NULL DEFAULT 0,
  last_error        TEXT         NULL,
  created_at        TIMESTAMPTZ  NOT NULL DEFAULT now(),
  posted_at         TIMESTAMPTZ  NULL
);
CREATE INDEX ledger_posting_pending ON ledger_posting (status, id);

-- The event outbox (today's event_outbox).
CREATE TABLE event_outbox (
  id           BIGSERIAL    PRIMARY KEY,
  routing_key  VARCHAR(64)  NOT NULL,
  payload      TEXT         NOT NULL,
  status       VARCHAR(16)  NOT NULL DEFAULT 'Pending',
  attempts     INTEGER      NOT NULL DEFAULT 0,
  last_error   TEXT         NULL,
  created_at   TIMESTAMPTZ  NOT NULL DEFAULT now()
);
CREATE INDEX event_outbox_pending ON event_outbox (status, id);

-- migrate:down
DROP TABLE event_outbox;
DROP TABLE ledger_posting;
DROP TABLE kyc_aml_card;
DROP TABLE payment_transaction;
DROP FUNCTION payment_transaction_append_only();
DROP TABLE player_payment_method;
DROP TABLE country_tax;
DROP TABLE payment_provider_per_player;
DROP TABLE payment_provider_per_country;
DROP TABLE hints_per_currency_per_payment_provider;
DROP TABLE payment_provider;
DROP TABLE payment_method_status;
DROP TABLE tax_type;
DROP TABLE payment_resolution;
DROP TABLE transaction_type;
DROP TABLE money_type;
DROP TABLE currency;
