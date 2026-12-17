-- migrate:up
-- boxpp_outbox is a queue table (docs/proposals/OUTBOX.md): a call lives milliseconds, inserted then deleted,
-- so autovacuum cleans it after a few hundred dead rows, at full speed, and keeps its statistics current
-- (as `tools/boxpp db new … --outbox` now creates it).
ALTER TABLE boxpp_outbox SET (
    autovacuum_vacuum_scale_factor = 0, autovacuum_vacuum_threshold = 500, autovacuum_vacuum_cost_delay = 0,
    autovacuum_analyze_scale_factor = 0, autovacuum_analyze_threshold = 500
);

-- migrate:down
ALTER TABLE boxpp_outbox RESET (
    autovacuum_vacuum_scale_factor, autovacuum_vacuum_threshold, autovacuum_vacuum_cost_delay,
    autovacuum_analyze_scale_factor, autovacuum_analyze_threshold
);
