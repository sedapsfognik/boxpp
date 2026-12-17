#!/usr/bin/env python3

"""Tests for `boxpp db` (boxpp_codegen/db.py: migrations, snapshots) and `boxpp sql-tables`
(sqlpp11 tables from a snapshot). Docker is not needed: the parts that run
databases are exercised by `tools/boxpp db check` and the Terraform environment.

    python3 -m unittest core/tests/tools/test_boxpp_db.py
"""

import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_codegen import db as boxpp_db  # noqa: E402
from boxpp_codegen.emit.sql_tables import normalize, table_names  # noqa: E402

_PG_DUMP = textwrap.dedent("""\
    \\restrict abc123
    --
    -- PostgreSQL database dump
    --
    -- Dumped from database version 16.16
    -- Dumped by pg_dump version 16.16

    CREATE TABLE public.notes (
        id bigint NOT NULL,
        public_id uuid NOT NULL,
        created_at timestamp(3) with time zone DEFAULT now() NOT NULL,
        updated_at timestamp with time zone DEFAULT now() NOT NULL
    );

    ALTER TABLE ONLY public.notes ALTER COLUMN id SET DEFAULT nextval('public.notes_id_seq'::regclass);

    \\unrestrict abc123

    """)


class TestNormalize(unittest.TestCase):
    def test_postgres_schema_prefix_is_dropped(self):
        out = normalize(_PG_DUMP, "postgres")
        self.assertIn("CREATE TABLE notes (", out)
        self.assertEqual(table_names(out), ["notes"])

    def test_postgres_not_null_moves_before_default(self):
        out = normalize(_PG_DUMP, "postgres")
        self.assertIn("created_at timestamp(3) with time zone NOT NULL DEFAULT now(),", out)
        self.assertIn("updated_at timestamp with time zone NOT NULL DEFAULT now()", out)
        self.assertNotIn("DEFAULT now() NOT NULL", out)

    def test_postgres_named_not_null_is_plain(self):
        ddl = ("CREATE TABLE public.account (\n"
               "    type_id integer CONSTRAINT account_type_id_not_null1 NOT NULL,\n"
               "    status_id integer DEFAULT 1 CONSTRAINT account_status_id_not_null1 NOT NULL\n"
               ");\n")
        out = normalize(ddl, "postgres")
        self.assertIn("    type_id integer NOT NULL,\n", out)
        self.assertIn("    status_id integer NOT NULL DEFAULT 1\n", out)
        self.assertNotIn("CONSTRAINT", out)

    def test_mysql_is_left_alone(self):
        ddl = "CREATE TABLE `a` (\n  `at` datetime(3) NOT NULL DEFAULT CURRENT_TIMESTAMP(3)\n);\n"
        self.assertEqual(normalize(ddl, "mysql"), ddl)
        self.assertEqual(table_names(ddl), ["a"])

    def test_postgres_check_constraints_are_dropped(self):
        ddl = ("CREATE TABLE public.account (\n"
               "    id bigint NOT NULL,\n"
               "    status character varying(8) DEFAULT 'open'::character varying NOT NULL,\n"
               "    CONSTRAINT account_status_check CHECK (((status)::text = ANY ((ARRAY['open'::character varying])::text[])))\n"
               ");\n")
        out = normalize(ddl, "postgres")
        self.assertNotIn("CHECK", out)
        self.assertIn("    status character varying(8) NOT NULL DEFAULT 'open'::character varying\n);", out)
        self.assertEqual(table_names(out), ["account"])


    def test_postgres_storage_parameters_are_dropped(self):
        ddl = ("CREATE TABLE public.boxpp_outbox (\n"
               "    id bigint NOT NULL,\n"
               "    request text NOT NULL\n"
               ")\n"
               "WITH (autovacuum_vacuum_scale_factor='0', autovacuum_vacuum_threshold='500');\n")
        out = normalize(ddl, "postgres")
        self.assertNotIn("autovacuum", out)
        self.assertTrue(out.endswith("    request text NOT NULL\n);\n"))
        self.assertEqual(table_names(out), ["boxpp_outbox"])


class TestCleanDump(unittest.TestCase):
    def test_run_specific_lines_are_dropped(self):
        out = boxpp_db._clean_dump("postgres", _PG_DUMP)
        self.assertNotIn("restrict", out)
        self.assertNotIn("Dumped from", out)
        self.assertNotIn("Dumped by", out)
        self.assertTrue(out.endswith(");\n\nALTER TABLE ONLY public.notes ALTER COLUMN id SET DEFAULT "
                                     "nextval('public.notes_id_seq'::regclass);\n"))


class TestService(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        spec_dir = self.tmp / "protocol" / "spec" / "service"
        spec_dir.mkdir(parents=True)
        (spec_dir / "OrdersService.yaml").write_text(textwrap.dedent("""\
            name: OrdersService
            type: service
            resources:
              mysql: [legacy]
              postgres: [orders, ledger]
              redis: [cache]
            """))

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def test_sql_resources_in_spec_order(self):
        spec = boxpp_db.find_service_spec(self.tmp)
        self.assertEqual(boxpp_db.sql_resources(spec), [("postgres", "orders"), ("postgres", "ledger"),
                                                        ("mysql", "legacy")])

    def test_new_migration(self):
        self.assertEqual(boxpp_db.cmd_new(self.tmp, "orders", "create_orders"), 0)
        files = list((self.tmp / "db" / "orders" / "migrations").glob("*_create_orders.sql"))
        self.assertEqual(len(files), 1)
        self.assertIn("-- migrate:up", files[0].read_text())
        self.assertIn("-- migrate:down", files[0].read_text())
        self.assertEqual(boxpp_db.migration_versions(files[0].parent), [files[0].name.split("_")[0]])

    def test_new_migration_needs_a_declared_database(self):
        with self.assertRaisesRegex(boxpp_db.DbError, "'cache' is not a postgres or mysql resource"):
            boxpp_db.cmd_new(self.tmp, "cache", "x")
        with self.assertRaisesRegex(boxpp_db.DbError, "lower_snake_case"):
            boxpp_db.cmd_new(self.tmp, "orders", "Add-Column")

    def test_new_outbox_migration(self):
        # --outbox: the migration that creates boxpp_outbox, boxpp's columns, in a PostgreSQL database.
        self.assertEqual(boxpp_db.cmd_new(self.tmp, "orders", "at_least_once", outbox=True), 0)
        files = list((self.tmp / "db" / "orders" / "migrations").glob("*_at_least_once.sql"))
        self.assertEqual(len(files), 1)
        text = files[0].read_text()
        self.assertIn("-- migrate:up\n", text)
        self.assertIn("CREATE TABLE boxpp_outbox (", text)
        for column in ("id              BIGSERIAL PRIMARY KEY", "client          TEXT NOT NULL",
                       "endpoint        TEXT NOT NULL", "request         TEXT NOT NULL", "ordering_key    TEXT,",
                       "status          TEXT NOT NULL DEFAULT 'Pending'", "attempts        INTEGER NOT NULL DEFAULT 0",
                       "next_attempt_at TIMESTAMPTZ NOT NULL DEFAULT now()", "last_error      TEXT,",
                       "created_at      TIMESTAMPTZ NOT NULL DEFAULT now()", "delivered_at    TIMESTAMPTZ\n"):
            with self.subTest(column=column):
                self.assertIn(column, text)
        self.assertIn("WHERE status = 'Pending'", text)
        # A queue table: vacuumed after a few hundred dead rows, at full speed.
        self.assertIn("autovacuum_vacuum_scale_factor = 0, autovacuum_vacuum_threshold = 500", text)
        self.assertIn("-- migrate:down\nDROP TABLE boxpp_outbox;", text)
        # Once per database.
        with self.assertRaisesRegex(boxpp_db.DbError, "already creates boxpp_outbox"):
            boxpp_db.cmd_new(self.tmp, "orders", "again", outbox=True)

    def test_new_outbox_migration_is_postgres_only(self):
        with self.assertRaisesRegex(boxpp_db.DbError, "'legacy' is a mysql database .* PostgreSQL only"):
            boxpp_db.cmd_new(self.tmp, "legacy", "at_least_once", outbox=True)
        self.assertFalse((self.tmp / "db" / "legacy").exists())

    def test_snapshot_needs_migrations(self):
        with self.assertRaisesRegex(boxpp_db.DbError, "has no migrations"):
            boxpp_db.render_snapshot(self.tmp, "postgres", "orders")


class TestImages(unittest.TestCase):
    def test_pinned_images(self):
        for kind in ("postgres", "mysql", "redis", "rabbitmq", "dbmate"):
            self.assertIn(":", boxpp_db.IMAGES[kind], kind)


class TestDemoSnapshots(unittest.TestCase):
    """The demo's committed snapshots match its migrations' header line."""

    DEMO = Path(__file__).resolve().parents[3] / "examples" / "demo_service"

    def test_every_demo_database_has_a_snapshot_naming_its_migrations(self):
        spec = boxpp_db.find_service_spec(self.DEMO)
        for _kind, name in boxpp_db.sql_resources(spec):
            snapshot = (self.DEMO / "db" / name / "schema.sql").read_text()
            versions = boxpp_db.migration_versions(boxpp_db.migrations_dir(self.DEMO, name))
            self.assertIn(f"-- Migrations: {', '.join(versions)}", snapshot, name)


@unittest.skipUnless(shutil.which("ddl2cpp") or os.environ.get("BOXPP_DDL2CPP"), "sqlpp11 ddl2cpp not available")
class TestGenerate(unittest.TestCase):
    def test_tables_from_the_demo_snapshot(self):
        ddl2cpp = os.environ.get("BOXPP_DDL2CPP") or shutil.which("ddl2cpp")
        demo = Path(__file__).resolve().parents[3] / "examples" / "demo_service" / "db" / "notes" / "schema.sql"
        tool = Path(__file__).resolve().parents[3] / "tools" / "boxpp"
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "db" / "notes"
            subprocess.run([sys.executable, str(tool), "sql-tables", str(demo), "-o", str(out), "--dialect", "postgres",
                            "--namespace", "db::notes", "--ddl2cpp", ddl2cpp], check=True)
            header = Path(str(out) + ".h").read_text()
        self.assertIn("struct Notes: sqlpp::table_t<Notes", header)
        self.assertIn("sqlpp::make_traits<sqlpp::time_point>;", header)  # created_at: NOT NULL with a default


if __name__ == "__main__":
    unittest.main()
