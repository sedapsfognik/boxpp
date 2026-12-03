#!/usr/bin/env python3

"""Migrations and schema snapshots of a service's own databases.

A service owns the SQL databases its spec declares (`resources.postgres` /
`resources.mysql`). Each has a folder next to the spec's service:

    <service>/db/<resource>/migrations/<timestamp>_<name>.sql   dbmate migrations (-- migrate:up / -- migrate:down)
    <service>/db/<resource>/schema.sql                          snapshot: what the migrations produce (generated, committed)

The build generates the sqlpp11 table classes from schema.sql (boxpp_sql_tables.py),
so building never needs a database. Commands (only Docker is needed):

    boxpp_db.py new <service_dir> <resource> <migration_name>   a new, empty migration
    boxpp_db.py snapshot <service_dir> [--resource notes]       apply the migrations to a throwaway
                                                                database and write schema.sql
    boxpp_db.py check <service_dir>                             fail when a schema.sql is not what the
                                                                migrations produce (for CI)

Migrations are applied by dbmate; the snapshot is dumped with the database's
own pg_dump / mysqldump, from the image pinned in service/infra/images.json (the one
the local Terraform environment runs), so it is the same on every machine.
"""

from __future__ import annotations

import argparse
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

sys.path.insert(0, str(Path(__file__).resolve().parent))
from boxpp_resources import load_resources  # noqa: E402

BOXPP_ROOT = Path(__file__).resolve().parent.parent
IMAGES = {k: v for k, v in json.loads((BOXPP_ROOT / "service" / "infra" / "images.json").read_text()).items()
          if not k.startswith("_")}
SQL_KINDS = ("postgres", "mysql")

_MIGRATION_TEMPLATE = """-- migrate:up


-- migrate:down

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
                      f"`tools/boxpp_db.py new {service_dir} {name} <migration_name>`")
    with ThrowawayDatabase(kind, name) as db:
        db.migrate(mdir)
        dump = _clean_dump(kind, db.dump())
    header = (f"-- db/{name}/schema.sql — the `{name}` {kind} database as its migrations leave it.\n"
              f"-- Generated by tools/boxpp_db.py snapshot ({IMAGES[kind]}) from db/{name}/migrations: DO NOT EDIT.\n"
              f"-- The build generates the sqlpp11 tables (db::{name}::…) from this file.\n"
              f"-- Migrations: {', '.join(versions)}\n\n")
    return header + dump


# ----------------------------------------------------------------------------
# Commands
# ----------------------------------------------------------------------------


def _selected(service_dir: Path, only: Optional[str]) -> List[Tuple[str, str]]:
    dbs = sql_resources(find_service_spec(service_dir))
    if only:
        dbs = [d for d in dbs if d[1] == only]
        if not dbs:
            raise DbError(f"'{only}' is not a postgres or mysql resource of this service")
    if not dbs:
        raise DbError("the service declares no postgres or mysql resources")
    return dbs


def cmd_new(service_dir: Path, resource: str, migration: str) -> int:
    _selected(service_dir, resource)
    if not re.fullmatch(r"[a-z0-9_]+", migration):
        raise DbError("the migration name must be lower_snake_case, e.g. add_notes_color")
    mdir = migrations_dir(service_dir, resource)
    mdir.mkdir(parents=True, exist_ok=True)
    stamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%d%H%M%S")
    path = mdir / f"{stamp}_{migration}.sql"
    path.write_text(_MIGRATION_TEMPLATE, encoding="utf-8")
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
            print(f"[boxpp db] {committed} is out of date — run `tools/boxpp_db.py snapshot {service_dir}`")
    print("[boxpp db] " + ("schema snapshots are out of date" if failed else "schema snapshots are up to date"))
    return 1 if failed else 0


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description="Migrations and schema snapshots of a service's own databases")
    sub = p.add_subparsers(dest="cmd", required=True)
    n = sub.add_parser("new", help="create an empty migration")
    n.add_argument("service_dir", type=Path)
    n.add_argument("resource")
    n.add_argument("migration")
    s = sub.add_parser("snapshot", help="write db/<resource>/schema.sql from the migrations")
    s.add_argument("service_dir", type=Path)
    s.add_argument("--resource")
    c = sub.add_parser("check", help="fail when a schema.sql is out of date")
    c.add_argument("service_dir", type=Path)
    a = p.parse_args(argv)
    try:
        if a.cmd == "new":
            return cmd_new(a.service_dir, a.resource, a.migration)
        if a.cmd == "snapshot":
            return cmd_snapshot(a.service_dir, a.resource)
        return cmd_check(a.service_dir)
    except DbError as e:
        print(f"[boxpp db] error: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
