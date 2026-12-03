-- migrate:up
CREATE TABLE note_audit (
  id             BIGINT      NOT NULL AUTO_INCREMENT PRIMARY KEY,
  note_public_id CHAR(36)    NOT NULL,
  action         VARCHAR(16) NOT NULL,
  at             DATETIME(3) NOT NULL DEFAULT CURRENT_TIMESTAMP(3)
) DEFAULT CHARSET = utf8mb4;

-- migrate:down
DROP TABLE note_audit;
