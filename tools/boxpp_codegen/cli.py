"""`tools/boxpp`: every boxpp generator and the database tool, as one command.

    boxpp <command> --help        a command's arguments

Generators write only files whose content changed. A spec that breaks the dialect
stops the command with `ERROR: …` and exit status 1, so CMake stops the build.
"""

import argparse
import sys
from pathlib import Path
from typing import List, Optional

from boxpp_codegen.common.errors import SpecError


def _models(a):
    from boxpp_codegen.emit import models
    for spec in a.specs:
        models.run(spec, a.out, a.namespace, a.model_namespace, a.strict)


def _service_settings(a):
    from boxpp_codegen.emit import models
    from boxpp_codegen.spec.settings import settings_path
    models.run(settings_path(a.spec), a.out, a.namespace)


def _enums(a):
    from boxpp_codegen.emit import enums
    for spec in a.specs:
        enums.run(spec, a.out, a.namespace, a.list)


def _proto(a):
    from boxpp_codegen.emit import proto
    for spec in a.specs:
        proto.run(spec, a.out, package=a.package, namespace=a.namespace, syntax=a.syntax)


def _types(a):
    from boxpp_codegen.emit import types
    if a.boxpp:
        if a.types_dir:
            raise SpecError("--boxpp writes boxpp's own types: it takes no types folder")
        types.run_boxpp(a.out, a.list)
    elif not a.types_dir:
        raise SpecError("give the project's spec/types folder, or --boxpp")
    else:
        types.run(a.types_dir, a.out, a.namespace or "boxpp", a.stamp, a.list)


def _js_enums(a):
    from boxpp_codegen.emit import js_enums
    js_enums.run(a.enums_dir, a.out)


def _qml_models(a):
    from boxpp_codegen.emit import qml_models
    qml_models.run(a.models_dir, a.out, a.enums, a.js)


def _service(a):
    from boxpp_codegen.emit import service
    service.run(a.spec, a.out, a.namespace, a.list)


def _service_headers(a):
    from boxpp_codegen.emit import service_headers
    if a.list:
        print(";".join(service_headers.list_models(a.spec)))
    elif a.out:
        service_headers.run(a.spec, a.out)
    else:
        raise SpecError("give -o <protocol dir>, or --list")


def _cpp_client(a):
    from boxpp_codegen.emit import cpp_client
    cpp_client.run(a.spec, a.out, a.models, a.namespace, a.list)


def _js_client(a):
    from boxpp_codegen.emit import js_client
    js_client.run(a.spec, a.out, a.models, a.enums)


def _uses_protobuf(a):
    from boxpp_codegen.spec.service import load_service_spec, uses_protobuf
    print("ON" if any(uses_protobuf(load_service_spec(spec)) for spec in a.specs) else "OFF")


def _sql_databases(a):
    from boxpp_codegen.spec.resources import sql_databases
    for kind, name in sql_databases(a.spec):
        print(kind, name)


def _sql_tables(a):
    from boxpp_codegen.emit import sql_tables
    sql_tables.generate(a.ddl2cpp, a.dialect, a.schema, a.out, a.namespace)


def _db(a):
    from boxpp_codegen import db
    try:
        if a.db_command == "new":
            return db.cmd_new(a.service_dir, a.resource, a.migration, a.outbox)
        if a.db_command == "snapshot":
            return db.cmd_snapshot(a.service_dir, a.resource)
        return db.cmd_check(a.service_dir)
    except db.DbError as e:
        print(f"[boxpp db] error: {e}", file=sys.stderr)
        return 1


def _parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(prog="boxpp", description="boxpp's generators and database tool.")
    sub = p.add_subparsers(dest="command", required=True, metavar="<command>")

    def command(name, run, help, *, out=None):
        c = sub.add_parser(name, help=help, description=help)
        c.set_defaults(run=run)
        if out:
            c.add_argument("-o", "--out", type=Path, required=True, help=out)
        return c

    def namespace(c, help="the project's C++ namespace (default: boxpp)"):
        c.add_argument("--namespace", default="boxpp", help=help)

    c = command("models", _models, "C++ models and their validators from model specs", out="output folder")
    c.add_argument("specs", nargs="+", type=Path, metavar="spec")
    namespace(c)
    c.add_argument("--model-namespace", default="",
                   help="the C++ namespace of the models themselves (boxpp's own: boxpp); a project's models are global")
    c.add_argument("--strict", action="store_true",
                   help="a key the model has no field for is an error (boxpp's settings models)")

    c = command("service-settings", _service_settings,
                "a service's settings model, <Name>SettingsBase, from its spec's resources:", out="output folder")
    c.add_argument("spec", type=Path)
    namespace(c)

    c = command("enums", _enums, "C++ enums and their conversions from enum specs", out="output folder")
    c.add_argument("specs", nargs="+", type=Path, metavar="spec")
    namespace(c)
    c.add_argument("--list", action="store_true", help="print the files, write nothing")

    c = command("proto", _proto, ".proto files from model specs", out="output folder")
    c.add_argument("specs", nargs="+", type=Path, metavar="spec")
    g = c.add_mutually_exclusive_group()
    g.add_argument("--namespace", help="package <ns>.service (C++: <ns>::service::<Message>)")
    g.add_argument("--package", help="the proto package, as is")
    c.add_argument("--syntax", choices=("proto2", "proto3"), default="proto3")

    c = command("types", _types, "C++ strong types from a spec/types folder", out="output folder")
    c.add_argument("types_dir", nargs="?", type=Path)
    c.add_argument("--namespace", help="the project's C++ namespace (default: boxpp)")
    c.add_argument("--stamp", type=Path, help="a file to write once done (CMake's output)")
    c.add_argument("--boxpp", action="store_true", help="boxpp's own types (uuid, base64) instead")
    c.add_argument("--list", action="store_true", help="print the files, write nothing")

    c = command("js-enums", _js_enums, "BoxppEnums.js from a spec/enums folder", out="the .js file")
    c.add_argument("enums_dir", type=Path)

    c = command("qml-models", _qml_models, "QML models from a spec/models folder", out="output folder")
    c.add_argument("models_dir", type=Path)
    c.add_argument("--enums", type=Path, help="the spec/enums folder")
    c.add_argument("--js", type=Path, help="also write BoxppModels.js here")

    c = command("service", _service, "the service class, endpoint headers and their results",
                out="output folder (<Spec>.hpp, <Spec>.cpp, endpoints/, results/)")
    c.add_argument("spec", type=Path)
    namespace(c)
    c.add_argument("--list", action="store_true", help="print the files, write nothing")

    c = command("service-headers", _service_headers, "HTTP header validators of a service")
    c.add_argument("spec", type=Path)
    c.add_argument("-o", "--out", type=Path, help="the protocol folder (writes generated/cpp/service/http_headers/)")
    c.add_argument("--list", action="store_true", help="print the header model names, `;`-separated")

    c = command("cpp-client", _cpp_client, "the C++ HTTP client of a service", out="output folder")
    c.add_argument("spec", type=Path)
    c.add_argument("--models", type=Path, help="the spec/models folder")
    namespace(c)
    c.add_argument("--list", action="store_true", help="print the files, write nothing")

    c = command("js-client", _js_client, "the TypeScript HTTP client of a service", out="output folder")
    c.add_argument("spec", type=Path)
    c.add_argument("--models", type=Path, help="the spec/models folder")
    c.add_argument("--enums", type=Path, help="the spec/enums folder")

    c = command("uses-protobuf", _uses_protobuf,
                "print ON when an HTTP endpoint of the services has a protobuf:: body or response, else OFF")
    c.add_argument("specs", nargs="+", type=Path, metavar="spec")

    c = command("sql-databases", _sql_databases, "print `<kind> <name>` for each SQL database a service declares")
    c.add_argument("spec", type=Path)

    c = command("sql-tables", _sql_tables, "sqlpp11 table classes from a schema.sql snapshot",
                out="the header path, without .h")
    c.add_argument("schema", type=Path)
    c.add_argument("--dialect", required=True, choices=("postgres", "mysql"))
    c.add_argument("--namespace", required=True, help="e.g. db::notes")
    c.add_argument("--ddl2cpp", required=True, type=Path, help="sqlpp11's ddl2cpp script")

    c = command("db", _db, "migrations and schema snapshots of a service's own databases")
    dbs = c.add_subparsers(dest="db_command", required=True, metavar="<db command>")
    n = dbs.add_parser("new", help="create an empty migration")
    n.add_argument("service_dir", type=Path)
    n.add_argument("resource")
    n.add_argument("migration")
    n.add_argument("--outbox", action="store_true",
                   help="the migration that creates boxpp_outbox, for at-least-once calls (PostgreSQL)")
    s = dbs.add_parser("snapshot", help="write db/<resource>/schema.sql from the migrations")
    s.add_argument("service_dir", type=Path)
    s.add_argument("--resource")
    k = dbs.add_parser("check", help="fail when a schema.sql is out of date")
    k.add_argument("service_dir", type=Path)
    return p


def main(argv: Optional[List[str]] = None) -> int:
    a = _parser().parse_args(argv)
    try:
        return a.run(a) or 0
    except (SpecError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
