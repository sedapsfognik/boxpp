#!/usr/bin/env python3

"""The generated C++ follows the no-throw and no-crash policy (.claude/rules/cpp-code.md).

Generates the C++ CMake generates for the core fixtures (core/tests/spec), boxpp's own types
(spec/types), the runtime settings and Telegram models, and the demo and ledger protocols into a
temporary folder,
then runs `tools/boxpp-nothrow`'s check on it: no `throw`, no throwing library call, nothing
undefined.

The generators run in this process (`boxpp_codegen.cli.main`, the code `tools/boxpp` runs), and
the legacy `type: external` scan is memoized per folder for the run: each model otherwise
re-reads every YAML file above it, which is most of the time. Only C++ is generated (no
.proto, QML or TypeScript).

    python3 -m unittest core/tests/tools/test_nothrow_generated.py
"""

import contextlib
import functools
import importlib.machinery
import importlib.util
import io
import sys
import tempfile
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
_ROOT = _HERE.parents[2]
_TOOLS = _ROOT / "tools"
sys.path.insert(0, str(_TOOLS))

from boxpp_codegen import cli  # noqa: E402
from boxpp_codegen.spec import types as spec_types  # noqa: E402


def _load_script(name: str, path: Path):
    """A Python script without the .py suffix (tools/boxpp-nothrow), as a module."""
    loader = importlib.machinery.SourceFileLoader(name, str(path))
    module = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(module)
    return module


def _boxpp(command: str, *args) -> None:
    """`tools/boxpp <command> <args>`, in this process; its output is shown only on failure."""
    out = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
        try:
            status = cli.main([command, *map(str, args)])
        except SystemExit as exc:
            status = exc.code
    if status:
        raise AssertionError(f"boxpp {command} {' '.join(map(str, args))} failed:\n{out.getvalue()}")


def _protocol(spec: Path, out: Path, namespace: str) -> None:
    """The C++ of boxpp_generate_protocol() for one protocol's spec/ folder (out is …/generated)."""
    models, enums, types, service = spec / "models", spec / "enums", spec / "types", spec / "service"
    for m in sorted(models.rglob("*.yaml")):
        if "http_headers" not in m.parts:
            _boxpp("models", m, "-o", out / "cpp/models" / m.parent.relative_to(models), "--namespace", namespace)
    if types.is_dir():
        _boxpp("types", types, "-o", out / "cpp/types", "--namespace", namespace)
    if enums.is_dir():
        _boxpp("enums", *sorted(enums.rglob("*.yaml")), "-o", out / "cpp/enums", "--namespace", namespace)
    for s in sorted(service.glob("*.yaml")):
        _boxpp("service", s, "-o", out / "cpp/service" / s.stem, "--namespace", namespace)
        _boxpp("service-headers", s, "-o", out.parent)
        _boxpp("cpp-client", s, "-o", out / "cpp/client", "--models", models, "--namespace", namespace)


class TestGeneratedCodeIsSafe(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.nothrow = _load_script("boxpp_nothrow", _TOOLS / "boxpp-nothrow")
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = out = Path(cls.tmp.name)
        scan = spec_types.load_external_types
        spec_types.load_external_types = functools.lru_cache(maxsize=None)(scan)
        try:
            _protocol(_ROOT / "examples/demo_service/protocol/spec", out / "demo/generated", "demo")
            _protocol(_ROOT / "examples/ledger_service/protocol/spec", out / "ledger/generated", "ledger_api")
            _boxpp("models", *sorted((_ROOT / "service/settings").glob("*.yaml")), "-o", out / "settings")
            _boxpp("models", *sorted((_ROOT / "service/telegram").glob("*.yaml")), "-o", out / "telegram")
            # boxpp's own models (boxpp::ServiceError) and enums, as service/CMakeLists.txt generates them
            _boxpp("enums", *sorted((_ROOT / "service/spec/enums").glob("*.yaml")), "-o", out / "boxpp_models/enums")
            _boxpp("models", *sorted((_ROOT / "service/spec/models").glob("*.yaml")), "-o", out / "boxpp_models/boxpp",
                   "--model-namespace", "boxpp")
            fixtures = _ROOT / "core/tests/spec"
            _boxpp("models", *sorted((fixtures / "models").glob("*.yaml")), "-o", out / "fixtures/models")
            _boxpp("enums", *sorted((fixtures / "enums").glob("*.yaml")), "-o", out / "fixtures/enums")
            _boxpp("types", fixtures / "types", "-o", out / "fixtures/types")
            _boxpp("types", "--boxpp", "-o", out / "boxpp_types")
        finally:
            spec_types.load_external_types = scan

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_every_generator_was_run(self):
        for rel in ("demo/generated/cpp/models", "demo/generated/cpp/service", "demo/generated/cpp/client",
                    "demo/generated/cpp/service/http_headers", "ledger/generated/cpp/models",
                    "ledger/generated/cpp/enums", "ledger/generated/cpp/types", "ledger/generated/cpp/service",
                    "ledger/generated/cpp/client", "settings", "telegram", "boxpp_models/enums", "boxpp_models/boxpp",
                    "fixtures/models", "fixtures/enums", "fixtures/types", "boxpp_types"):
            with self.subTest(folder=rel):
                self.assertTrue(any((self.out / rel).rglob("*.hpp")), f"no C++ generated in {rel}")

    def test_generated_cpp_passes_the_nothrow_check(self):
        self.assertEqual(self.nothrow.check_paths([self.out], skip_generated=False), [])

    def test_http_results_never_throw(self):
        endpoints = sorted(self.out.glob("*/generated/cpp/service/*/endpoints/Http*.hpp"))
        results = sorted(self.out.glob("*/generated/cpp/service/*/results/*Result.?pp"))
        self.assertTrue(endpoints)
        self.assertTrue(results)
        for header in endpoints + results:
            text = header.read_text(encoding="utf-8")
            with self.subTest(header=header.name):
                self.assertNotIn("logic_error", text)
                self.assertNotIn("<stdexcept>", text)
                self.assertNotIn("HandlerGuard", text)


if __name__ == "__main__":
    unittest.main()
