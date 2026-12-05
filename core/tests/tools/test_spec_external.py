#!/usr/bin/env python3

"""Tests for tools/boxpp_codegen/spec/external.py — load_external_types() and validation."""

import os
import sys
import tempfile
import textwrap
import unittest

import yaml

# Add tools/ to path so we can import the generator.
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_codegen.spec.external import (
    ExternalTypeInfo,
    VALID_TRANSPORT_TYPES,
    load_external_types,
)

# Resolve fixture directories relative to this test file.
_TESTS_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # core/tests
_VALID_DIR = os.path.join(_TESTS_DIR, "spec", "external")
_INVALID_DIR = os.path.join(_TESTS_DIR, "spec", "external_invalid")
_MODEL_DIR = os.path.join(_TESTS_DIR, "spec", "external_models")


# ── Happy-path: valid specs ──────────────────────────────────────────


class TestLoadValidExternalTypes(unittest.TestCase):
    """Tests that valid external type specs load correctly."""

    def setUp(self):
        self.registry = load_external_types(_VALID_DIR)

    # -- ms type (Milliseconds.yaml) --

    def test_ms_loaded(self):
        self.assertIn("ms", self.registry)

    def test_ms_name(self):
        self.assertEqual(self.registry["ms"].name, "ms")

    def test_ms_transport_type(self):
        self.assertEqual(self.registry["ms"].transport_type, "i64")

    def test_ms_gen_type(self):
        self.assertEqual(self.registry["ms"].gen_type, "std::chrono::milliseconds")

    def test_ms_wrap(self):
        self.assertEqual(self.registry["ms"].wrap, "std::chrono::milliseconds({value})")

    def test_ms_unwrap(self):
        self.assertEqual(self.registry["ms"].unwrap, "{value}.count()")

    def test_ms_include(self):
        self.assertEqual(self.registry["ms"].include, "<chrono>")

    def test_ms_description_present(self):
        self.assertTrue(len(self.registry["ms"].description) > 0)

    def test_ms_wrap_placeholder(self):
        """wrap expression must contain {value} so codegen can substitute."""
        self.assertIn("{value}", self.registry["ms"].wrap)

    def test_ms_unwrap_placeholder(self):
        """unwrap expression must contain {value} so codegen can substitute."""
        self.assertIn("{value}", self.registry["ms"].unwrap)

    # -- timestamp type (Timestamp.yaml) --

    def test_timestamp_loaded(self):
        self.assertIn("timestamp", self.registry)

    def test_timestamp_transport_type(self):
        self.assertEqual(self.registry["timestamp"].transport_type, "i64")

    def test_timestamp_gen_type(self):
        self.assertEqual(self.registry["timestamp"].gen_type,
                         "std::chrono::system_clock::time_point")

    def test_timestamp_wrap(self):
        self.assertEqual(
            self.registry["timestamp"].wrap,
            "std::chrono::system_clock::time_point(std::chrono::milliseconds({value}))")

    def test_timestamp_unwrap(self):
        self.assertEqual(
            self.registry["timestamp"].unwrap,
            "std::chrono::duration_cast<std::chrono::milliseconds>"
            "({value}.time_since_epoch()).count()")

    def test_timestamp_include(self):
        self.assertEqual(self.registry["timestamp"].include, "<chrono>")

    # -- General registry properties --

    def test_registry_count(self):
        """Only valid external types should be loaded."""
        self.assertEqual(len(self.registry), 2)

    def test_registry_keys_match_names(self):
        """Registry keys must equal the 'name' field in each spec."""
        for key, info in self.registry.items():
            self.assertEqual(key, info.name)

    def test_all_transport_types_valid(self):
        for info in self.registry.values():
            self.assertIn(info.transport_type, VALID_TRANSPORT_TYPES)

    def test_all_have_gen_type(self):
        for info in self.registry.values():
            self.assertTrue(len(info.gen_type) > 0)

    def test_all_have_include(self):
        for info in self.registry.values():
            self.assertTrue(len(info.include) > 0)


# ── Validation: invalid specs ────────────────────────────────────────


class TestLoadInvalidExternalTypes(unittest.TestCase):
    """Tests that invalid specs are rejected (not loaded into the registry)."""

    def setUp(self):
        self.registry = load_external_types(_INVALID_DIR)

    def test_no_valid_types_loaded(self):
        """All specs in external_invalid/ are intentionally broken."""
        self.assertEqual(len(self.registry), 0,
                         f"Expected empty registry but got: {list(self.registry.keys())}")

    def test_missing_name_rejected(self):
        self.assertNotIn("", self.registry)

    def test_bad_transport_rejected(self):
        self.assertNotIn("bad_transport", self.registry)

    def test_no_wrap_placeholder_rejected(self):
        self.assertNotIn("no_wrap_placeholder", self.registry)

    def test_no_unwrap_placeholder_rejected(self):
        self.assertNotIn("no_unwrap_placeholder", self.registry)

    def test_missing_gen_type_rejected(self):
        self.assertNotIn("missing_gen_type", self.registry)

    def test_missing_transport_rejected(self):
        self.assertNotIn("missing_transport", self.registry)

    def test_non_external_type_skipped(self):
        """Specs with type != 'external' must be silently ignored."""
        self.assertNotIn("NotExternal", self.registry)

    def test_cpp_not_dict_rejected(self):
        self.assertNotIn("cpp_not_dict", self.registry)


# ── Edge cases ───────────────────────────────────────────────────────


class TestLoadEdgeCases(unittest.TestCase):
    """Edge cases: empty dir, missing dir, mixed content."""

    def test_nonexistent_directory_returns_empty(self):
        registry = load_external_types("/nonexistent/path/that/does/not/exist")
        self.assertEqual(len(registry), 0)

    def test_empty_directory_returns_empty(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 0)

    def test_non_yaml_files_ignored(self):
        """Files without .yaml extension should be silently skipped."""
        with tempfile.TemporaryDirectory() as tmpdir:
            txt = os.path.join(tmpdir, "readme.txt")
            with open(txt, "w") as f:
                f.write("name: foo\ntype: external\ntransport_type: i64\n")
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 0)

    def test_malformed_yaml_skipped(self):
        """Invalid YAML content should be skipped with a warning, not crash."""
        with tempfile.TemporaryDirectory() as tmpdir:
            bad = os.path.join(tmpdir, "bad.yaml")
            with open(bad, "w") as f:
                f.write(":\n  :\n    - ][")
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 0)

    def test_yaml_with_scalar_content_skipped(self):
        """YAML that parses to a non-dict (e.g. scalar) must be ignored."""
        with tempfile.TemporaryDirectory() as tmpdir:
            scalar = os.path.join(tmpdir, "scalar.yaml")
            with open(scalar, "w") as f:
                f.write("just a plain string")
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 0)

    def test_yaml_with_list_content_skipped(self):
        """YAML that parses to a list must be ignored."""
        with tempfile.TemporaryDirectory() as tmpdir:
            lst = os.path.join(tmpdir, "list.yaml")
            with open(lst, "w") as f:
                f.write("- one\n- two\n")
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 0)


# ── Dynamic spec construction ────────────────────────────────────────


class TestDynamicSpecs(unittest.TestCase):
    """Build specs on the fly to test specific validation boundaries."""

    def _write_spec(self, tmpdir, filename, content):
        path = os.path.join(tmpdir, filename)
        with open(path, "w", encoding="utf-8") as f:
            f.write(textwrap.dedent(content))
        return path

    def test_every_valid_transport_type_accepted(self):
        """Every primitive in VALID_TRANSPORT_TYPES must be accepted."""
        for t in sorted(VALID_TRANSPORT_TYPES):
            with tempfile.TemporaryDirectory() as tmpdir:
                self._write_spec(tmpdir, f"{t}.yaml", f"""\
                    name: test_{t}
                    type: external
                    transport_type: {t}
                    cpp:
                      gen_type: TestType
                      wrap: "TestType({{value}})"
                      unwrap: "{{value}}.get()"
                      include: "<test>"
                """)
                registry = load_external_types(tmpdir)
                self.assertIn(f"test_{t}", registry,
                              f"transport_type '{t}' should be accepted")

    def test_missing_wrap_field_rejected(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "no_wrap.yaml", """\
                name: no_wrap
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  unwrap: "{value}.get()"
                  include: "<foo>"
            """)
            registry = load_external_types(tmpdir)
            self.assertNotIn("no_wrap", registry)

    def test_missing_unwrap_field_rejected(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "no_unwrap.yaml", """\
                name: no_unwrap
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  wrap: "Foo({value})"
                  include: "<foo>"
            """)
            registry = load_external_types(tmpdir)
            self.assertNotIn("no_unwrap", registry)

    def test_empty_wrap_rejected(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "empty_wrap.yaml", """\
                name: empty_wrap
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  wrap: ""
                  unwrap: "{value}.get()"
                  include: "<foo>"
            """)
            registry = load_external_types(tmpdir)
            self.assertNotIn("empty_wrap", registry)

    def test_empty_unwrap_rejected(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "empty_unwrap.yaml", """\
                name: empty_unwrap
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  wrap: "Foo({value})"
                  unwrap: ""
                  include: "<foo>"
            """)
            registry = load_external_types(tmpdir)
            self.assertNotIn("empty_unwrap", registry)

    def test_missing_include_still_accepted(self):
        """include is optional — type is still valid without it."""
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "no_include.yaml", """\
                name: no_include
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  wrap: "Foo({value})"
                  unwrap: "{value}.get()"
            """)
            registry = load_external_types(tmpdir)
            self.assertIn("no_include", registry)

    def test_description_is_optional(self):
        with tempfile.TemporaryDirectory() as tmpdir:
            self._write_spec(tmpdir, "no_desc.yaml", """\
                name: no_desc
                type: external
                transport_type: i32
                cpp:
                  gen_type: Foo
                  wrap: "Foo({value})"
                  unwrap: "{value}.get()"
                  include: "<foo>"
            """)
            registry = load_external_types(tmpdir)
            self.assertIn("no_desc", registry)
            self.assertEqual(registry["no_desc"].description, "")

    def test_multiple_types_in_one_directory(self):
        """Multiple valid specs in the same directory all load."""
        with tempfile.TemporaryDirectory() as tmpdir:
            for i in range(5):
                self._write_spec(tmpdir, f"type{i}.yaml", f"""\
                    name: type{i}
                    type: external
                    transport_type: i64
                    cpp:
                      gen_type: Type{i}
                      wrap: "Type{i}({{value}})"
                      unwrap: "{{value}}.val()"
                      include: "<type{i}>"
                """)
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 5)
            for i in range(5):
                self.assertIn(f"type{i}", registry)

    def test_mixed_valid_and_invalid_only_valid_loaded(self):
        """When a directory has valid and invalid specs, only valid ones load."""
        with tempfile.TemporaryDirectory() as tmpdir:
            # Valid
            self._write_spec(tmpdir, "good.yaml", """\
                name: good
                type: external
                transport_type: i32
                cpp:
                  gen_type: Good
                  wrap: "Good({value})"
                  unwrap: "{value}.get()"
                  include: "<good>"
            """)
            # Invalid — bad transport
            self._write_spec(tmpdir, "bad.yaml", """\
                name: bad
                type: external
                transport_type: invalid_primitive
                cpp:
                  gen_type: Bad
                  wrap: "Bad({value})"
                  unwrap: "{value}.get()"
                  include: "<bad>"
            """)
            registry = load_external_types(tmpdir)
            self.assertEqual(len(registry), 1)
            self.assertIn("good", registry)
            self.assertNotIn("bad", registry)


# ── ExternalTypeInfo dataclass ───────────────────────────────────────


class TestExternalTypeInfo(unittest.TestCase):
    """Tests for the ExternalTypeInfo dataclass itself."""

    def test_fields_stored(self):
        info = ExternalTypeInfo(
            name="test",
            transport_type="i32",
            gen_type="TestType",
            wrap="TestType({value})",
            unwrap="{value}.get()",
            include="<test>",
            description="A test type",
        )
        self.assertEqual(info.name, "test")
        self.assertEqual(info.transport_type, "i32")
        self.assertEqual(info.gen_type, "TestType")
        self.assertEqual(info.wrap, "TestType({value})")
        self.assertEqual(info.unwrap, "{value}.get()")
        self.assertEqual(info.include, "<test>")
        self.assertEqual(info.description, "A test type")

    def test_description_defaults_empty(self):
        info = ExternalTypeInfo(
            name="x", transport_type="i32", gen_type="X",
            wrap="X({value})", unwrap="{value}.x()", include="<x>",
        )
        self.assertEqual(info.description, "")

    def test_equality(self):
        a = ExternalTypeInfo("a", "i32", "A", "A({value})", "{value}.a()", "<a>")
        b = ExternalTypeInfo("a", "i32", "A", "A({value})", "{value}.a()", "<a>")
        self.assertEqual(a, b)

    def test_inequality(self):
        a = ExternalTypeInfo("a", "i32", "A", "A({value})", "{value}.a()", "<a>")
        b = ExternalTypeInfo("b", "i32", "A", "A({value})", "{value}.a()", "<a>")
        self.assertNotEqual(a, b)


# ── VALID_TRANSPORT_TYPES constant ───────────────────────────────────


class TestValidTransportTypes(unittest.TestCase):
    """Sanity checks for the VALID_TRANSPORT_TYPES set."""

    def test_contains_all_integer_types(self):
        for t in ("i8", "i16", "i32", "i64", "u8", "u16", "u32", "u64"):
            self.assertIn(t, VALID_TRANSPORT_TYPES)

    def test_contains_float_types(self):
        self.assertIn("f32", VALID_TRANSPORT_TYPES)
        self.assertIn("f64", VALID_TRANSPORT_TYPES)

    def test_contains_string(self):
        self.assertIn("string", VALID_TRANSPORT_TYPES)

    def test_contains_bool(self):
        self.assertIn("bool", VALID_TRANSPORT_TYPES)

    def test_no_cpp_types(self):
        """C++ types like int64_t should NOT be valid transport types."""
        for t in ("int", "int64_t", "double", "float", "std::string"):
            self.assertNotIn(t, VALID_TRANSPORT_TYPES)


# ── External types as model properties ────────────────────────────────


class TestExternalTypeAsModelProperty(unittest.TestCase):
    """Test that external types can be resolved when used as model field types."""

    @classmethod
    def setUpClass(cls):
        cls.registry = load_external_types(_VALID_DIR)
        model_path = os.path.join(_MODEL_DIR, "TimedEvent.yaml")
        with open(model_path, "r", encoding="utf-8") as f:
            cls.model = yaml.safe_load(f)
        cls.fields = {field["name"]: field for field in cls.model["fields"]}

    # -- Model spec structure --

    def test_model_has_four_fields(self):
        self.assertEqual(len(self.fields), 4)

    def test_model_has_event_id_field(self):
        self.assertIn("event_id", self.fields)

    def test_model_has_score_field(self):
        self.assertIn("score", self.fields)

    def test_model_has_duration_field(self):
        self.assertIn("duration", self.fields)

    def test_model_has_created_at_field(self):
        self.assertIn("created_at", self.fields)

    # -- Primitive fields are NOT in the external registry --

    def test_string_field_not_external(self):
        self.assertNotIn(self.fields["event_id"]["type"], self.registry)

    def test_i64_field_not_external(self):
        self.assertNotIn(self.fields["score"]["type"], self.registry)

    # -- ms field resolves through external registry --

    def test_ms_field_type_is_ms(self):
        self.assertEqual(self.fields["duration"]["type"], "ms")

    def test_ms_field_resolves_to_external(self):
        self.assertIn(self.fields["duration"]["type"], self.registry)

    def test_ms_field_gen_type(self):
        info = self.registry[self.fields["duration"]["type"]]
        self.assertEqual(info.gen_type, "std::chrono::milliseconds")

    def test_ms_field_transport_type(self):
        """On the wire, ms should be serialized as i64."""
        info = self.registry[self.fields["duration"]["type"]]
        self.assertEqual(info.transport_type, "i64")

    def test_ms_field_wrap_substitution(self):
        info = self.registry[self.fields["duration"]["type"]]
        result = info.wrap.replace("{value}", "42")
        self.assertEqual(result, "std::chrono::milliseconds(42)")

    def test_ms_field_unwrap_substitution(self):
        info = self.registry[self.fields["duration"]["type"]]
        result = info.unwrap.replace("{value}", "myVar")
        self.assertEqual(result, "myVar.count()")

    # -- timestamp field resolves through external registry --

    def test_timestamp_field_type_is_timestamp(self):
        self.assertEqual(self.fields["created_at"]["type"], "timestamp")

    def test_timestamp_field_resolves_to_external(self):
        self.assertIn(self.fields["created_at"]["type"], self.registry)

    def test_timestamp_field_gen_type(self):
        info = self.registry[self.fields["created_at"]["type"]]
        self.assertEqual(info.gen_type, "std::chrono::system_clock::time_point")

    def test_timestamp_field_transport_type(self):
        info = self.registry[self.fields["created_at"]["type"]]
        self.assertEqual(info.transport_type, "i64")

    def test_timestamp_field_wrap_substitution(self):
        info = self.registry[self.fields["created_at"]["type"]]
        result = info.wrap.replace("{value}", "1711497600000")
        self.assertEqual(result,
                         "std::chrono::system_clock::time_point"
                         "(std::chrono::milliseconds(1711497600000))")

    def test_timestamp_field_unwrap_substitution(self):
        info = self.registry[self.fields["created_at"]["type"]]
        result = info.unwrap.replace("{value}", "tp")
        self.assertEqual(result,
                         "std::chrono::duration_cast<std::chrono::milliseconds>"
                         "(tp.time_since_epoch()).count()")

    # -- Full field resolution --

    def test_every_field_is_external_or_primitive(self):
        """Every field should either be a known external type or a primitive."""
        primitives = VALID_TRANSPORT_TYPES | {"string", "bool"}
        for name, field in self.fields.items():
            ftype = field["type"]
            is_external = ftype in self.registry
            is_primitive = ftype in primitives
            self.assertTrue(
                is_external or is_primitive,
                f"Field '{name}' has type '{ftype}' which is "
                f"neither external nor primitive")

    def test_external_fields_share_same_include(self):
        """Both ms and timestamp use <chrono>."""
        ms_info = self.registry[self.fields["duration"]["type"]]
        ts_info = self.registry[self.fields["created_at"]["type"]]
        self.assertEqual(ms_info.include, ts_info.include)


if __name__ == "__main__":
    unittest.main()
