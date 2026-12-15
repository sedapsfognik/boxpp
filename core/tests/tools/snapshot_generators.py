#!/usr/bin/env python3

"""Write every generator's output for the demo and ledger protocols, the runtime settings,
the Telegram Bot API models, boxpp's own models (service/spec) and the core test fixtures into one folder — the way CMake runs
`tools/boxpp`.

Used to restructure tools/ safely: snapshot before a change, snapshot after,
and compare (only intended differences may remain).

    python3 core/tests/tools/snapshot_generators.py <out_dir> [--tools <tools_dir>]
    diff -r <before> <after>

--tools runs `tools/boxpp` from another checkout (e.g. a git worktree of the
commit before the change). Not a unittest: it needs no assertions, the diff is
the result.
"""

import argparse
import subprocess
import sys
from pathlib import Path

_ROOT = Path(__file__).resolve().parents[3]


def _run(tools, command, *args):
    cmd = [sys.executable, str(tools / "boxpp"), command, *map(str, args)]
    result = subprocess.run(cmd, capture_output=True, text=True, cwd=_ROOT)
    if result.returncode != 0:
        raise SystemExit(f"boxpp {command} failed ({' '.join(map(str, args))}):\n{result.stdout}{result.stderr}")


def _protocol(tools, spec, out, ns):
    """boxpp_generate_protocol(): what it generates for one protocol's spec/ folder."""
    models, enums, types, service = spec / "models", spec / "enums", spec / "types", spec / "service"
    for m in sorted(models.rglob("*.yaml")):
        if "http_headers" in m.parts:
            continue
        rel = m.parent.relative_to(models)
        _run(tools, "models", m, "-o", out / "cpp/models" / rel, "--namespace", ns)
        if rel.parts in ((), ("requests",)):
            _run(tools, "proto", m, "-o", out / "cpp/models" / rel, "--namespace", ns)
    if types.is_dir():
        _run(tools, "types", types, "-o", out / "cpp/types", "--namespace", ns)
    if enums.is_dir():
        _run(tools, "enums", *sorted(enums.rglob("*.yaml")), "-o", out / "cpp/enums", "--namespace", ns)
        _run(tools, "js-enums", enums, "-o", out / "qml/enums/BoxppEnums.js")
    _run(tools, "qml-models", models, "-o", out / "qml/models", "--enums", enums, "--js", out / "qml/models/BoxppModels.js")
    for s in sorted(service.glob("*.yaml")):
        _run(tools, "service", s, "-o", out / "cpp/service" / s.stem, "--namespace", ns)
        _run(tools, "service-headers", s, "-o", out.parent)
        _run(tools, "cpp-client", s, "-o", out / "cpp/client", "--models", models, "--namespace", ns)
        _run(tools, "js-client", s, "-o", out / "js/client", "--models", models, "--enums", enums)


def main(argv=None) -> int:
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("out", type=Path)
    p.add_argument("--tools", type=Path, default=_ROOT / "tools")
    a = p.parse_args(argv)
    out, tools = a.out.resolve(), a.tools.resolve()

    _protocol(tools, _ROOT / "examples/demo_service/protocol/spec", out / "demo/generated", "demo")
    _protocol(tools, _ROOT / "examples/ledger_service/protocol/spec", out / "ledger/generated", "ledger_api")

    _run(tools, "models", *sorted((_ROOT / "service/settings").glob("*.yaml")), "-o", out / "settings")
    _run(tools, "models", *sorted((_ROOT / "service/telegram").glob("*.yaml")), "-o", out / "telegram")
    _run(tools, "enums", *sorted((_ROOT / "service/spec/enums").glob("*.yaml")), "-o", out / "boxpp_models/enums")
    _run(tools, "models", *sorted((_ROOT / "service/spec/models").glob("*.yaml")), "-o", out / "boxpp_models/boxpp",
         "--model-namespace", "boxpp")

    fixtures = _ROOT / "core/tests/spec"
    fixture_models = sorted((fixtures / "models").glob("*.yaml"))
    _run(tools, "models", *fixture_models, "-o", out / "fixtures/models")
    _run(tools, "proto", *fixture_models, "-o", out / "fixtures/models", "--package", "boxpp.testproto",
         "--syntax", "proto2")
    _run(tools, "enums", *sorted((fixtures / "enums").glob("*.yaml")), "-o", out / "fixtures/enums")
    _run(tools, "types", fixtures / "types", "-o", out / "fixtures/types")
    _run(tools, "types", "--boxpp", "-o", out / "boxpp_types")
    print(f"snapshot: {sum(1 for f in out.rglob('*') if f.is_file())} files in {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
