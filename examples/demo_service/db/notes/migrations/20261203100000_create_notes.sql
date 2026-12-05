-- migrate:up
CREATE TABLE notes (
  id         BIGSERIAL      PRIMARY KEY,
  public_id  UUID           NOT NULL UNIQUE,
  text       VARCHAR(1024)  NOT NULL,
  pinned     BOOLEAN        NOT NULL,
  attachment TEXT           NULL,
  remind_in  BIGINT         NULL,
  created_at TIMESTAMPTZ(3) NOT NULL DEFAULT now()
);

-- migrate:down
DROP TABLE notes;
