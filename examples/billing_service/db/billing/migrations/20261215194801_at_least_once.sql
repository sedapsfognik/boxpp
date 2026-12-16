-- migrate:up
-- billing's two outboxes become boxpp's one (docs/proposals/OUTBOX.md): what billing owes the ledger
-- (ledger_posting) and RabbitMQ (event_outbox) are at-least-once calls now, in boxpp_outbox. Nothing is
-- in production, so the old tables go without their rows.
DROP TABLE event_outbox;
DROP TABLE ledger_posting;

-- boxpp's at-least-once calls (docs/proposals/OUTBOX.md), written by `tools/boxpp db new … --outbox`:
-- boxpp writes them with the transaction that causes them and delivers them; the service never reads
-- or writes this table itself.
CREATE TABLE boxpp_outbox (
    id              BIGSERIAL PRIMARY KEY,
    client          TEXT NOT NULL,                       -- "<Service>/<server>", or "rmq/<connection>"
    endpoint        TEXT NOT NULL,                       -- the client's method, or "publish"
    request         TEXT NOT NULL,                       -- the request as JSON; never a credential
    ordering_key    TEXT,                                -- one key's calls go in order
    status          TEXT NOT NULL DEFAULT 'Pending',     -- Pending, Delivered, Refused (boxpp::OutboxStatus)
    attempts        INTEGER NOT NULL DEFAULT 0,
    next_attempt_at TIMESTAMPTZ NOT NULL DEFAULT now(),
    last_error      TEXT,
    created_at      TIMESTAMPTZ NOT NULL DEFAULT now(),
    delivered_at    TIMESTAMPTZ
);
CREATE INDEX boxpp_outbox_due ON boxpp_outbox (next_attempt_at, id) WHERE status = 'Pending';
CREATE INDEX boxpp_outbox_ordering ON boxpp_outbox (ordering_key, id) WHERE status = 'Pending';

-- migrate:down
DROP TABLE boxpp_outbox;

CREATE TABLE ledger_posting (
  id                BIGSERIAL    PRIMARY KEY,
  transaction_uuid  VARCHAR(36)  NOT NULL,
  call              VARCHAR(32)  NOT NULL,
  body              TEXT         NOT NULL,
  status            VARCHAR(16)  NOT NULL DEFAULT 'Pending',
  attempts          INTEGER      NOT NULL DEFAULT 0,
  last_error        TEXT         NULL,
  created_at        TIMESTAMPTZ  NOT NULL DEFAULT now(),
  posted_at         TIMESTAMPTZ  NULL
);
CREATE INDEX ledger_posting_pending ON ledger_posting (status, id);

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
