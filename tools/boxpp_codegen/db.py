"""Migrations and schema snapshots of a service's own databases.

A service owns the SQL databases its spec declares (`resources.postgres` /
`resources.mysql`) that have a folder next to the spec's service:

    <service>/db/<resource>/migrations/<timestamp>_<name>.sql   dbmate migrations (-- migrate:up / -- migrate:down)
    <service>/db/<resource>/schema.sql                          snapshot: what the migrations produce (generated, committed)

The build generates the sqlpp11 table classes from schema.sql (`boxpp sql-tables`),
so building never needs a database. A declared resource with no db/<resource>/ folder is a
database the service uses but doesn't own (a read replica of one of its own, another service's):
nothing migrates it, snapshots it or generates tables for it, and the environment says where it is. Commands (only Docker is needed):

    boxpp db new <service_dir> <resource> <migration_name>   a new, empty migration
    boxpp db new … --outbox                                  a migration creating boxpp_outbox, where the
                                                             service's at-least-once calls are written
                                                             (PostgreSQL; docs/proposals/OUTBOX.md)
    boxpp db snapshot <service_dir> [--resource notes]       apply the migrations to a throwaway
                                                             database and write schema.sql
    boxpp db check <service_dir>                             fail when a schema.sql is not what the
                                                             migrations produce (for CI)

Migrations are applied by dbmate; the snapshot is dumped with the database's
own pg_dump / mysqldump, from the image pinned in service/infra/images.json (the one
the local Terraform environment runs), so it is the same on every machine.
"""

from __future__ import annotations

import datetime as dt
import difflib
import json
import re
import secrets
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import yaml

from boxpp_codegen.spec.resources import load_resources

BOXPP_ROOT = Path(__file__).resolve().parents[2]
IMAGES = {k: v for k, v in json.loads((BOXPP_ROOT / "service" / "infra" / "images.json").read_text()).items()
          if not k.startswith("_")}
SQL_KINDS = ("postgres", "mysql")

_MIGRATION_TEMPLATE = """-- migrate:up


-- migrate:down

"""


# boxpp_outbox: boxpp's table, the same columns in every service (boxpp::PostgresOutboxStore reads and
# writes it; the service never does). A call is pending until delivered (then deleted) or refused; the
# retry job takes the due ones oldest first, and one ordering key's calls in order (the two partial
# indexes). It is a queue table: rows live milliseconds, so autovacuum cleans it after a few hundred dead
# rows, at full speed, and keeps its statistics current (the database's autovacuum_naptime bounds how
# soon; docs/proposals/OUTBOX.md).
_OUTBOX_MIGRATION = """-- migrate:up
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
) WITH (
    autovacuum_vacuum_scale_factor = 0, autovacuum_vacuum_threshold = 500, autovacuum_vacuum_cost_delay = 0,
    autovacuum_analyze_scale_factor = 0, autovacuum_analyze_threshold = 500
);
CREATE INDEX boxpp_outbox_due ON boxpp_outbox (next_attempt_at, id) WHERE status = 'Pending';
CREATE INDEX boxpp_outbox_ordering ON boxpp_outbox (ordering_key, id) WHERE status = 'Pending';

-- migrate:down
DROP TABLE boxpp_outbox;
"""


class DbError(RuntimeError):
    pass


# ----------------------------------------------------------------------------
# The service and its databases
# ----------------------------------------------------------------------------


def find_service_spec(service_dir: Path) -> Path:
    specs = []
    for p in sorted((service_dir / "protocol" / "spec" / "service").glob("*.yaml")):
        data = yaml.safe_load(p.read_text(encoding="utf-8")) or {}
        if isinstance(data, dict) and data.get("type") == "service":
            specs.append(p)
    if len(specs) != 1:
        raise DbError(f"{service_dir}: expected one service spec in protocol/spec/service/, found {len(specs)}")
    return specs[0]


def sql_resources(spec_path: Path) -> List[Tuple[str, str]]:
    """[(kind, name)] for every SQL database the service declares, in spec order."""
    spec = yaml.safe_load(spec_path.read_text(encoding="utf-8")) or {}
    resources = load_resources(spec, str(spec_path))
    return [(kind, name) for kind in SQL_KINDS for name in resources[kind]]


def migrations_dir(service_dir: Path, name: str) -> Path:
    return service_dir / "db" / name / "migrations"


def migration_versions(mdir: Path) -> List[str]:
    return sorted(m.group(1) for p in mdir.glob("*.sql") if (m := re.match(r"(\d+)_", p.name)))


# ----------------------------------------------------------------------------
# Docker
# ----------------------------------------------------------------------------


def _docker(*args: str, check: bool = True, capture: bool = True) -> str:
    r = subprocess.run(["docker", *args], capture_output=capture, text=True)
    if check and r.returncode != 0:
        raise DbError(f"docker {' '.join(args[:3])} … failed:\n{r.stdout}{r.stderr}")
    return r.stdout


class ThrowawayDatabase:
    """A fresh database container on a private network, reachable as `db`."""

    def __init__(self, kind: str, name: str):
        self.kind, self.name = kind, name
        tag = secrets.token_hex(4)
        self.network = f"boxpp-snapshot-{tag}"
        self.container = f"boxpp-snapshot-{name}-{tag}"
        self.password = "snapshot"

    def __enter__(self):
        _docker("network", "create", self.network)
        env = (["-e", f"POSTGRES_PASSWORD={self.password}", "-e", f"POSTGRES_DB={self.name}"]
               if self.kind == "postgres" else
               ["-e", f"MYSQL_ROOT_PASSWORD={self.password}", "-e", f"MYSQL_DATABASE={self.name}"])
        _docker("run", "-d", "--name", self.container, "--network", self.network, "--network-alias", "db",
                *env, IMAGES[self.kind])
        return self

    def __exit__(self, *exc):
        _docker("rm", "-f", self.container, check=False)
        _docker("network", "rm", self.network, check=False)

    @property
    def url(self) -> str:
        if self.kind == "postgres":
            return f"postgres://postgres:{self.password}@db:5432/{self.name}?sslmode=disable"
        return f"mysql://root:{self.password}@db:3306/{self.name}"

    def migrate(self, mdir: Path) -> None:
        r = subprocess.run(["docker", "run", "--rm", "--network", self.network,
                            "-v", f"{mdir.resolve()}:/migrations:ro", IMAGES["dbmate"],
                            "--url", self.url, "--migrations-dir", "/migrations", "--no-dump-schema",
                            "--wait", "--wait-timeout", "180s", "up"],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise DbError(f"applying {mdir} failed:\n{r.stdout}{r.stderr}")

    def dump(self) -> str:
        if self.kind == "postgres":
            return _docker("exec", self.container, "pg_dump", "-U", "postgres", "--schema-only", "--no-owner",
                           "--no-privileges", "--exclude-table=public.schema_migrations", self.name)
        return _docker("exec", self.container, "mysqldump", "-uroot", f"-p{self.password}", "--no-data",
                       "--skip-comments", "--no-tablespaces", "--skip-add-drop-table",
                       f"--ignore-table={self.name}.schema_migrations", self.name)


def _clean_dump(kind: str, dump: str) -> str:
    """Drop what differs between runs and versions of the same image: pg_dump's
    per-run \\restrict keys and version comments, trailing blank lines."""
    lines = []
    for line in dump.splitlines():
        if re.match(r"^\\(un)?restrict\b", line):
            continue
        if re.match(r"^-- Dumped (from database|by pg_dump) version", line):
            continue
        lines.append(line.rstrip())
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines) + "\n"


def render_snapshot(service_dir: Path, kind: str, name: str) -> str:
    mdir = migrations_dir(service_dir, name)
    versions = migration_versions(mdir)
    if not versions:
        raise DbError(f"{kind} '{name}' has no migrations in {mdir} — create one with "
                      f"`tools/boxpp db new {service_dir} {name} <migration_name>`")
    with ThrowawayDatabase(kind, name) as db:
        db.migrate(mdir)
        dump = _clean_dump(kind, db.dump())
    header = (f"-- db/{name}/schema.sql — the `{name}` {kind} database as its migrations leave it.\n"
              f"-- Generated by tools/boxpp db snapshot ({IMAGES[kind]}) from db/{name}/migrations: DO NOT EDIT.\n"
              f"-- The build generates the sqlpp11 tables (db::{name}::…) from this file.\n"
              f"-- Migrations: {', '.join(versions)}\n\n")
    return header + dump


# ----------------------------------------------------------------------------
# Commands
# ----------------------------------------------------------------------------


def _selected(service_dir: Path, only: Optional[str], owned_only: bool = True) -> List[Tuple[str, str]]:
    # A SQL resource with no db/<name>/ folder is a database this service doesn't create or migrate
    # (a read replica, another service's database): it has no migrations and no snapshot.
    dbs = sql_resources(find_service_spec(service_dir))
    if owned_only:
        dbs = [d for d in dbs if (service_dir / "db" / d[1]).is_dir()]
    if only:
        dbs = [d for d in dbs if d[1] == only]
        if not dbs:
            raise DbError(f"'{only}' is not a postgres or mysql resource of this service")
    if not dbs:
        raise DbError("the service declares no postgres or mysql resources")
    return dbs


def cmd_new(service_dir: Path, resource: str, migration: str, outbox: bool = False) -> int:
    """A new migration of `resource`: empty, or with `outbox` the one that creates boxpp_outbox."""
    kind, _ = _selected(service_dir, resource, owned_only=False)[0]
    if not re.fullmatch(r"[a-z0-9_]+", migration):
        raise DbError("the migration name must be lower_snake_case, e.g. add_notes_color")
    if outbox and kind != "postgres":
        raise DbError(f"--outbox: '{resource}' is a {kind} database — boxpp_outbox is written through "
                      f"boxpp::SqlTransaction, PostgreSQL only")
    mdir = migrations_dir(service_dir, resource)
    if outbox and any("CREATE TABLE boxpp_outbox" in p.read_text(encoding="utf-8") for p in mdir.glob("*.sql")):
        raise DbError(f"--outbox: db/{resource}/migrations already creates boxpp_outbox")
    mdir.mkdir(parents=True, exist_ok=True)
    stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%d%H%M%S")
    path = mdir / f"{stamp}_{migration}.sql"
    path.write_text(_OUTBOX_MIGRATION if outbox else _MIGRATION_TEMPLATE, encoding="utf-8")
    print(path)
    return 0


def cmd_snapshot(service_dir: Path, only: Optional[str]) -> int:
    for kind, name in _selected(service_dir, only):
        out = service_dir / "db" / name / "schema.sql"
        print(f"[boxpp db] {kind} '{name}': applying migrations to a throwaway {IMAGES[kind]} …", flush=True)
        out.write_text(render_snapshot(service_dir, kind, name), encoding="utf-8")
        print(f"[boxpp db] wrote {out}")
    return 0


def cmd_check(service_dir: Path) -> int:
    failed = False
    for kind, name in _selected(service_dir, None):
        committed = service_dir / "db" / name / "schema.sql"
        print(f"[boxpp db] {kind} '{name}': checking {committed} …", flush=True)
        expected = render_snapshot(service_dir, kind, name)
        actual = committed.read_text(encoding="utf-8") if committed.exists() else ""
        if actual != expected:
            failed = True
            sys.stdout.writelines(difflib.unified_diff(actual.splitlines(True), expected.splitlines(True),
                                                       str(committed), "what the migrations produce"))
            print(f"[boxpp db] {committed} is out of date — run `tools/boxpp db snapshot {service_dir}`")
    print("[boxpp db] " + ("schema snapshots are out of date" if failed else "schema snapshots are up to date"))
    return 1 if failed else 0
