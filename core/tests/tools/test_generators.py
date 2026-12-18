#!/usr/bin/env python3

"""Tests for the generators' output.

Each test runs `tools/boxpp <command>` the way CMake does (a subprocess) on a
small protocol written to a temporary folder, and checks what it wrote.

    python3 -m unittest core/tests/tools/test_generators.py
"""

import os
import re
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

_TOOLS = Path(__file__).resolve().parent.parent.parent.parent / "tools"
sys.path.insert(0, str(_TOOLS))

from boxpp_codegen.emit import cpp_client  # noqa: E402
from boxpp_codegen.spec import service as svc  # noqa: E402
from boxpp_codegen.spec.types import load_registry  # noqa: E402
from boxpp_codegen.spec.enums import find_enum_spec  # noqa: E402
from boxpp_codegen.emit.enums import underlying_type  # noqa: E402

_FIXTURES = Path(__file__).resolve().parent.parent / "spec"


def _boxpp(*args):
    return subprocess.run([sys.executable, str(_TOOLS / "boxpp"), *map(str, args)], capture_output=True, text=True)


def _run(command, *args):
    """Run `boxpp <command>`; its stdout+stderr, failing the test on a non-zero exit."""
    result = _boxpp(command, *args)
    if result.returncode != 0:
        raise AssertionError(f"boxpp {command} failed:\n{result.stdout}{result.stderr}")
    return result.stdout + result.stderr


class _Protocol:
    """A protocol's spec/ folder in a temporary directory: write(path, yaml)."""

    def __init__(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.spec = self.root / "spec"
        self.out = self.root / "out"
        (self.spec / "models").mkdir(parents=True)

    def write(self, rel, text):
        path = self.spec / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(textwrap.dedent(text).lstrip(), encoding="utf-8")
        return path

    def close(self):
        self.tmp.cleanup()



class TestSettingsModels(unittest.TestCase):
    """Settings models refuse unknown keys: `--strict` (boxpp's settings), and a service's settings model,
    generated from its spec (`boxpp service-settings`) or derived from that one."""

    def setUp(self):
        self.p = _Protocol()
        self.addCleanup(self.p.close)
        self.service = self.p.write("service/OrdersService.yaml", """
            name: OrdersService
            type: service
            resources:
              http: [main]
              postgres: [orders]
            settings: OrdersSettings
            http/main/get/health:
              responses:
                200: json::Health
            """)
        self.p.write("models/Health.yaml", "name: Health\ntype: object\nproperties:\n  ok: bool\n")
        self.own = self.p.write("models/settings/OrdersSettings.yaml",
                                "name: OrdersSettings\ntype: OrdersServiceSettingsBase\nproperties:\n  batch: u32\n")

    def test_strict_option(self):
        model = self.p.write("models/Plain.yaml", "name: Plain\ntype: object\nproperties:\n  x: i32\n")
        _run("models", model, "-o", self.p.out / "loose")
        self.assertNotIn("unknownField", (self.p.out / "loose" / "PlainValidator.cpp").read_text())
        _run("models", model, "-o", self.p.out / "strict", "--strict")
        validator = (self.p.out / "strict" / "PlainValidator.cpp").read_text()
        self.assertIn('reader.unknownField({"x"}); unknown.has_value()', validator)
        self.assertIn('errors.add("[" + *unknown + "] is not a field of Plain (x)");', validator)

    def test_the_generated_settings_model(self):
        _run("service-settings", self.service, "-o", self.p.out, "--namespace", "orders")
        self.assertEqual(sorted(f.name for f in self.p.out.iterdir()),
                         ["OrdersServiceSettingsBase.cpp", "OrdersServiceSettingsBase.hpp",
                          "OrdersServiceSettingsBaseValidator.cpp", "OrdersServiceSettingsBaseValidator.hpp",
                          "OrdersServiceSettingsBaseValidator.tpp"])
        header = (self.p.out / "OrdersServiceSettingsBase.hpp").read_text()
        self.assertIn("        BaseSettings base;\n        HttpSettings mainHttp;\n        DbSettings ordersPostgres;\n", header)
        self.assertIn('#include "HttpSettings.hpp"', header)   # boxpp's settings models, by file name
        self.assertIn('{"base", "main_http", "orders_postgres"}',
                      (self.p.out / "OrdersServiceSettingsBaseValidator.cpp").read_text())

    def test_the_service_settings_model_derives_and_is_strict(self):
        _run("models", self.own, "-o", self.p.out)
        header = (self.p.out / "OrdersSettings.hpp").read_text()
        self.assertIn("        DbSettings ordersPostgres;\n        uint32_t batch;\n", header)
        validator = (self.p.out / "OrdersSettingsValidator.cpp").read_text()
        self.assertIn('{"base", "main_http", "orders_postgres", "batch"}', validator)
        self.assertIn('#include "OrdersServiceSettingsBaseValidator.hpp"', (self.p.out / "OrdersSettingsValidator.hpp").read_text()
                      + validator)


class TestCli(unittest.TestCase):
    """tools/boxpp: one command per generator; a bad spec is `ERROR: …` and exit status 1."""

    def test_several_specs_in_one_call(self):
        p = _Protocol()
        self.addCleanup(p.close)
        a = p.write("models/A.yaml", "name: A\ntype: object\nproperties:\n  x:\n    type: i32\n")
        b = p.write("models/B.yaml", "name: B\ntype: object\nproperties:\n  y:\n    type: string\n")
        _run("models", a, b, "-o", p.out)
        self.assertEqual(sorted(f.name for f in p.out.iterdir()),
                         ["A.cpp", "A.hpp", "AValidator.cpp", "AValidator.hpp", "AValidator.tpp",
                          "B.cpp", "B.hpp", "BValidator.cpp", "BValidator.hpp", "BValidator.tpp"])

    def test_a_bad_spec_is_an_error(self):
        p = _Protocol()
        self.addCleanup(p.close)
        bad = p.write("models/Bad.yaml", "name: Bad\ntype: object\nproperties:\n  x:\n    type: array\n")
        result = _boxpp("models", bad, "-o", p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("ERROR: field 'x' uses bare 'type: array'", result.stderr)

    def test_arguments_are_checked(self):
        self.assertEqual(_boxpp("models", "-o", "x").returncode, 2)          # no spec
        self.assertEqual(_boxpp("frobnicate").returncode, 2)                 # no such command
        result = _boxpp("types", "-o", "x")                                 # neither a folder nor --boxpp
        self.assertEqual(result.returncode, 1)
        self.assertIn("--boxpp", result.stderr)

class TestEnums(unittest.TestCase):
    def test_underlying_type_holds_every_value(self):
        self.assertEqual(underlying_type("E", [0, 1, 255]), "uint8_t")
        self.assertEqual(underlying_type("E", [0, 300]), "uint16_t")
        self.assertEqual(underlying_type("E", [-5, 70000]), "int32_t")
        self.assertEqual(underlying_type("E", [-1, 1]), "int8_t")
        self.assertEqual(underlying_type("E", [0, 2 ** 40]), "uint64_t")

    def test_header_has_banner_and_no_shared_alias(self):
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("enums/Big.yaml", """
            name: Big
            type: integer_enum
            values:
              - Low: -5
              - High: 70000
            groups:
              isEdge: [Low, High]
            """)
        _run("enums", spec, "-o", p.out, "--namespace", "proto")
        header = (p.out / "Big.hpp").read_text()
        self.assertIn("enum class Big : int32_t", header)
        self.assertTrue(header.startswith("// Generated by boxpp enums from Big.yaml — DO NOT EDIT\n"))
        self.assertNotIn("using u_t", header)   # one per enum would clash when two are included
        # The enum alone: its conversions and groups are files of their own.
        self.assertNotIn("toString", header)
        self.assertNotIn("isEdge", header)
        conversions = (p.out / "BigConversions.cpp").read_text()
        # Every value, in the spec's order, for code that walks them all (a catalog table's seed).
        self.assertIn("std::vector<proto::Big> allValues<proto::Big>() noexcept\n{\n  return {\n"
                      "    proto::Big::Low,\n    proto::Big::High,\n  };", conversions)

    def test_conversions_are_boxpps_templates_specialized_and_declared_apart(self):
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("enums/Big.yaml", "name: Big\ntype: integer_enum\nvalues:\n  - Low: -5\n  - High: 70000\n")
        _run("enums", spec, "-o", p.out, "--namespace", "proto")
        self.assertEqual(sorted(f.name for f in p.out.iterdir()),
                         ["Big.hpp", "BigConversions.cpp", "BigConversions.hpp"])  # no groups: no Groups files
        header = (p.out / "BigConversions.hpp").read_text()
        self.assertIn('#include "Big.hpp"', header)
        self.assertIn("#include <boxpp/EnumConversions.hpp>", header)
        self.assertIn("std::optional<std::string_view> toString(Big value) noexcept;", header)
        self.assertIn("int32_t toInt(Big value) noexcept;", header)
        self.assertIn("template<>\nstd::optional<proto::Big> fromInt<proto::Big>(int32_t value) noexcept;", header)
        self.assertIn("template<>\nstd::vector<proto::Big> allValues<proto::Big>() noexcept;", header)
        # Another namespace names boxpp's templates too: proto::fromInt<Big> is boxpp::fromInt<Big>.
        self.assertIn("using boxpp::fromInt;", header)
        self.assertNotIn("return", header)   # declarations only
        impl = (p.out / "BigConversions.cpp").read_text()
        self.assertIn('#include "BigConversions.hpp"', impl)
        self.assertIn("    case 70000:\n      return proto::Big::High;", impl)
        listed = _boxpp("enums", spec, "-o", p.out, "--namespace", "proto", "--list")
        self.assertEqual(listed.stdout.split(), [str(p.out / n) for n in
                                                 ("Big.hpp", "BigConversions.hpp", "BigConversions.cpp")])

    def test_groups_are_functions_of_their_own_with_a_plain_overload_for_numbers(self):
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("enums/Game.yaml", """
            name: Game
            type: integer_enum
            values:
              - Cash: 1
              - Sng: 2
            groups:
              isCashGame: [Cash]
            set_groups:
              tournament_games: [Sng]
            pot_type:
              Holdem: [Cash, Sng]
            """)
        _run("enums", spec, "-o", p.out)
        header = (p.out / "GameGroups.hpp").read_text()
        self.assertIn("bool isCashGame(Game value) noexcept;", header)
        self.assertIn("bool isCashGame(uint8_t value) noexcept;", header)   # not a template
        self.assertIn("const std::set<uint8_t>& getCashGame() noexcept;", header)
        self.assertIn("const std::set<uint8_t>& tournamentGames() noexcept;", header)
        self.assertIn("std::string getPotTypeStr(Game value) noexcept;", header)
        self.assertNotIn("enable_if", header)
        self.assertNotIn("{\n  return", header)
        impl = (p.out / "GameGroups.cpp").read_text()
        self.assertIn("const std::optional<Game> known = fromInt<Game>(value);", impl)
        self.assertIn('    case Game::Cash:\n    case Game::Sng:\n      return "Holdem";', impl)

    def test_js_enums_number_plain_values_like_cpp(self):
        p = _Protocol()
        self.addCleanup(p.close)
        out = p.out / "BoxppEnums.js"
        _run("js-enums", _FIXTURES / "enums", "-o", out)
        js = out.read_text()
        self.assertIn("var UserRole = Object.freeze({ Admin: 0, Moderator: 1, User: 2, Guest: 3 })", js)
        self.assertNotIn("{__version__}", js)

    def test_string_enum_strings_include_aliases(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("enums/Color.yaml", """
            name: Color
            type: string_enum
            values: [Red, Green]
            string_aliases:
              Red: [red, RED]
            """)
        model = p.write("models/Paint.yaml", "name: Paint\ntype: object\nproperties:\n  color:\n    type: Color\n")
        self.assertEqual(find_enum_spec("Color", str(model)), ("string_enum", ["Red", "Green", "red", "RED"]))

    def test_string_enum_values_map_names_to_wire_strings(self):
        # `values: {Name: "wire"}`: the name is the C++ value, the string what is written and read.
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("enums/AnswerType.yaml", """
            name: AnswerType
            type: string_enum
            values:
              AsyncFormResponse: "async-form-response"
              Error: "error"
            """)
        model = p.write("models/Answer.yaml", "name: Answer\ntype: object\nproperties:\n  type:\n    type: AnswerType\n")
        self.assertEqual(find_enum_spec("AnswerType", str(model)),
                         ("string_enum", ["async-form-response", "error"]))  # never the C++ names
        _run("enums", spec, "-o", p.out)
        self.assertIn("  AsyncFormResponse = 0,", (p.out / "AnswerType.hpp").read_text())
        conversions = (p.out / "AnswerTypeConversions.cpp").read_text()
        self.assertIn('    case AnswerType::AsyncFormResponse:\n      return "async-form-response";', conversions)
        self.assertIn('  if (text == "async-form-response")', conversions)
        self.assertNotIn('  if (text == "AsyncFormResponse")', conversions)
        # toString() spells it the wire's way, so every generated writer does too.
        self.assertNotIn('return "AsyncFormResponse";', conversions)

    def test_mapped_values_are_refused_where_they_mean_nothing(self):
        p = _Protocol()
        self.addCleanup(p.close)
        numbered = p.write("enums/Level.yaml", "name: Level\ntype: integer_enum\nvalues:\n  Low: 1\n")
        result = _boxpp("enums", numbered, "-o", p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("is for a string_enum", result.stderr)
        empty = p.write("enums/Mode.yaml", "name: Mode\ntype: string_enum\nvalues:\n  Fast: 1\n")
        result = _boxpp("enums", empty, "-o", p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("write its wire string", result.stderr)


class TestModels(unittest.TestCase):
    def test_string_enum_field_validates_against_its_enum(self):
        # Every string_enum field gets its enum's values, not only UserRole's.
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("enums/Color.yaml", "name: Color\ntype: string_enum\nvalues: [Red, Green]\n")
        model = p.write("models/Paint.yaml", "name: Paint\ntype: object\nproperties:\n  color:\n    type: Color\n")
        _run("models", model, "-o", p.out)
        validator = (p.out / "PaintValidator.hpp").read_text()
        self.assertIn('"color", {"Red", "Green"}', validator)
        self.assertTrue(validator.startswith("// Generated by boxpp models from Paint.yaml — DO NOT EDIT\n"))
        self.assertNotIn("{__version__}", validator + (p.out / "Paint.hpp").read_text())


    def test_the_spec_is_read_as_yaml(self):
        # A trailing comment is not part of a pattern, and quotes are not part of a value.
        p = _Protocol()
        self.addCleanup(p.close)
        model = p.write("models/Word.yaml", """
            name: Word
            type: object
            description: >
              One word,
              folded over two lines.
            properties:
              text:
                type: string
                pattern: "^[a-z]+$"   # lower-case letters only
                example: "hello"
              note:
                type: optional<string>
                example: null
            """)
        _run("models", model, "-o", p.out)
        validator = (p.out / "WordValidator.hpp").read_text()
        self.assertIn('"text", R"(^[a-z]+$)", std::nullopt, std::nullopt, std::optional<std::string>("hello")', validator)
        self.assertIn('std::optional<std::string>("null")', validator)
        _run("proto", model, "-o", p.out)
        self.assertIn("// One word, folded over two lines.", (p.out / "Word.proto").read_text())

class TestModelNamespace(unittest.TestCase):
    """`--model-namespace`: the models themselves in a C++ namespace (boxpp's own, boxpp::ServiceError);
    without it a project's models are global."""

    def setUp(self):
        self.p = _Protocol()
        self.addCleanup(self.p.close)
        self.p.write("enums/Kind.yaml", "name: Kind\ntype: string_enum\nvalues: [One, Two]\n")
        self.model = self.p.write("models/Fault.yaml",
                                  "name: Fault\ntype: object\nproperties:\n  kind: Kind\n  message: string\n")

    def test_every_file_is_in_the_namespace_its_includes_outside(self):
        _run("models", self.model, "-o", self.p.out, "--namespace", "boxpp", "--model-namespace", "boxpp")
        for name in ("Fault.hpp", "Fault.cpp", "FaultValidator.hpp", "FaultValidator.tpp", "FaultValidator.cpp"):
            text = (self.p.out / name).read_text()
            with self.subTest(file=name):
                self.assertEqual(text.count("namespace boxpp\n{"), 1)
                self.assertIn("} // namespace boxpp", text)
                opened = text.index("namespace boxpp\n{")
                self.assertNotIn("#include", text[opened:text.index("} // namespace boxpp")])
        validator = (self.p.out / "FaultValidator.hpp").read_text()
        # The .tpp is included last, after the namespace is closed (it opens its own).
        self.assertTrue(validator.rstrip().endswith('#include "FaultValidator.tpp"'))
        self.assertLess(validator.index("} // namespace boxpp"), validator.index('#include "FaultValidator.tpp"'))
        # The enum is in the same namespace: no `using boxpp::Kind;` inside it.
        self.assertNotIn("using boxpp::Kind;", (self.p.out / "Fault.hpp").read_text())

    def test_without_it_the_models_are_global(self):
        _run("models", self.model, "-o", self.p.out, "--namespace", "boxpp")
        header = (self.p.out / "Fault.hpp").read_text()
        self.assertNotIn("namespace boxpp\n{", header)
        self.assertIn("using boxpp::Kind;", header)
        self.assertIn("class Fault : public boxpp::Model {", header)


class TestNestedModels(unittest.TestCase):
    """A nested model is held by value, create() takes the fields in the spec's order, and every
    model compares field by field."""

    def _generate(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("models/Place.yaml", "name: Place\ntype: object\nproperties:\n  city: string\n")
        order = p.write("models/Order.yaml", """
            name: Order
            type: object
            properties:
              id: u64
              to: Place
              tags: array<string>
              from: optional<Place>
              back:
                type: Place
                nullable: true
              note: optional<string>
            """)
        _run("models", order, "-o", p.out)
        self.model_impl = (p.out / "Order.cpp").read_text()
        return (p.out / "Order.hpp").read_text(), (p.out / "OrderValidator.hpp").read_text(), \
            (p.out / "OrderValidator.cpp").read_text()

    def test_a_nested_model_is_a_value(self):
        model, _, _ = self._generate()
        self.assertIn("    const Place& to() const noexcept;\n", model)
        self.assertIn("    const std::optional<Place>& from() const noexcept;\n", model)
        self.assertIn("    const std::optional<Place>& back() const noexcept;\n", model, "nullable: null is absent")
        self.assertIn("    Place to_;\n", model)
        self.assertIn("    std::optional<Place> from_{};\n", model)
        self.assertNotIn("shared_ptr<Place>", model)
        self.assertNotIn("Place::CPtr", model)
        self.assertIn("    using CPtr = std::shared_ptr<const Order>;", model, "whole models are still handed out as pointers")

    def test_fields_go_in_the_specs_order(self):
        model, validator, impl = self._generate()
        params = ("uint64_t id, const Place& to, const std::vector<std::string>& tags, const std::optional<Place>& from, "
                  "const std::optional<Place>& back, const std::optional<std::string>& note")
        self.assertIn(f"    static CreateResult create({params}) noexcept;", validator)
        self.assertIn(f"CreateResult createFromMemory({params}) noexcept;", validator)
        self.assertIn("Order(ConstructKey, uint64_t id, Place to, std::vector<std::string> tags, std::optional<Place> from, "
                      "std::optional<Place> back, std::optional<std::string> note) noexcept;", model)
        self.assertIn("createFromMemory(id, *to, tags, from, back, note);", impl, "the reader passes them in the same order")

    def test_the_reader_needs_a_required_nested_model(self):
        _, _, impl = self._generate()
        self.assertIn('errors.add("[to] is required");', impl)
        self.assertIn("    if (!to.has_value()) {\n        return {nullptr, errors.str()};\n    }\n", impl)
        self.assertIn('} else if (reader.isNullField("back").has_value()) {\n        errors.add("[back] is required");', impl)
        self.assertNotIn('errors.add("[from] is required")', impl)
        self.assertIn("PlaceValidator::write(model.to(), nestedWriter)", impl)
        self.assertIn("PlaceValidator::write(*model.from(), nestedWriter)", impl)
        self.assertIn('writer.setRawJsonField("back", "null")', impl, "a null required nullable model is written as null")

    def test_every_model_has_a_digest_of_its_fields_in_order(self):
        model, _, _ = self._generate()
        self.assertIn("    std::string digest() const noexcept;\n", model)
        self.assertIn("    void addTo(boxpp::Fnv1a& target) const noexcept;\n", model)
        self.assertIn("#include <boxpp/Fnv1a.hpp>\n", model)
        self.assertIn("std::string Order::digest() const noexcept\n{\n    boxpp::Fnv1a target;\n    addTo(target);\n"
                      "    return target.hex();\n}\n", self.model_impl)
        self.assertIn("void Order::addTo(boxpp::Fnv1a& target) const noexcept\n{\n"
                      "    target.addNumber(static_cast<std::uint64_t>(id_));\n"
                      "    to_.addTo(target);\n"
                      "    target.addNumber(tags_.size());\n"
                      "    for (const std::string& element : tags_)\n    {\n        target.addText(element);\n    }\n"
                      "    target.addNumber(from_ ? 1 : 0);\n"
                      "    if (from_)\n    {\n        const Place& present = *from_;\n        present.addTo(target);\n    }\n",
                      self.model_impl)

    def test_every_model_writes_itself_as_json_text(self):
        model, _, _ = self._generate()
        self.assertIn("    std::string toJson() const noexcept;\n", model)
        self.assertNotIn("nlohmann", self.model_impl, "the JSON library stays in boxpp's core")
        self.assertIn("#include \"OrderValidator.hpp\"\n", self.model_impl)
        self.assertIn("#include <boxpp/model/JsonText.hpp>\n", self.model_impl)
        self.assertIn("std::string Order::toJson() const noexcept\n{\n"
                      "    const boxpp::WriteResult<std::string> written = boxpp::writeJsonText([this](boxpp::DataWriter& writer) "
                      "{ return OrderValidator::write(*this, writer); });\n"
                      "    if (written.data) {\n        return *written.data;\n    }\n"
                      "    boxpp::fatal(\"Order::toJson: a valid Order does not write: \" + written.error.value_or(\"no text\"));\n}\n",
                      self.model_impl)

    def test_every_model_compares_field_by_field(self):
        model, _, _ = self._generate()
        impl = self.model_impl
        fields = "std::tie(id_, to_, tags_, from_, back_, note_)"
        other = "std::tie(other.id_, other.to_, other.tags_, other.from_, other.back_, other.note_)"
        self.assertIn(f"bool Order::operator==(const Order& other) const noexcept\n{{\n    return {fields} == {other};\n}}", impl)
        self.assertIn(f"bool Order::operator<(const Order& other) const noexcept\n{{\n    return {fields} < {other};\n}}", impl)
        self.assertIn("bool Order::operator!=(const Order& other) const noexcept\n{\n    return !(*this == other);\n}", impl)
        self.assertIn("    bool operator!=(const Order& other) const noexcept;\n", model)
        self.assertIn("#include <tuple>\n", impl)

    def test_the_model_header_declares_and_its_cpp_defines(self):
        model, _, _ = self._generate()
        impl = self.model_impl
        self.assertNotIn("inline", model)
        self.assertNotIn("return ", model)         # no function body in the header
        self.assertIn("        explicit ConstructKey() noexcept = default;\n", model)
        self.assertIn('#include "Order.hpp"\n', impl)
        self.assertNotIn("ConstructKey::ConstructKey", impl)
        self.assertIn("Order::Order(ConstructKey /*key*/, uint64_t id, Place to,", impl)
        self.assertIn("    : id_(std::move(id))\n    , to_(std::move(to))\n", impl)
        self.assertIn("const Place& Order::to() const noexcept\n{\n    return to_;\n}\n", impl)

    def test_a_model_without_fields_compares_too(self):
        p = _Protocol()
        self.addCleanup(p.close)
        empty = p.write("models/Ping.yaml", "name: Ping\ntype: object\nproperties: {}\n")
        _run("models", empty, "-o", p.out)
        impl = (p.out / "Ping.cpp").read_text()
        self.assertIn("bool Ping::operator==(const Ping& /*other*/) const noexcept\n{\n    return true;\n}", impl)
        self.assertIn("bool Ping::operator<(const Ping& /*other*/) const noexcept\n{\n    return false;\n}", impl)
        self.assertIn("Ping::Ping(ConstructKey /*key*/) noexcept\n{\n}\n", impl)

    def test_a_float_array_refuses_nan(self):
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("models/Series.yaml", "name: Series\ntype: object\nproperties:\n  points: array<f64>\n")
        _run("models", spec, "-o", p.out)
        impl = (p.out / "SeriesValidator.cpp").read_text()
        self.assertIn("if (std::isnan(element)) {", impl)
        self.assertIn("#include <cmath>\n", impl)

    def test_a_model_nesting_itself_is_an_error(self):
        p = _Protocol()
        self.addCleanup(p.close)
        node = p.write("models/Node.yaml", "name: Node\ntype: object\nproperties:\n  next: optional<Node>\n")
        result = _boxpp("models", node, "-o", p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("model 'Node' nests itself by value: Node.next (Node)", result.stderr)
        self.assertFalse((p.out / "Node.hpp").exists(), "nothing is written")


class TestFields(unittest.TestCase):
    """Every model has `struct M::Fields` (its fields by name, in the spec's order), create(const Fields&)
    and fields(); a braced list always means Fields."""

    def _generate(self, name, yaml):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("models/Place.yaml", "name: Place\ntype: object\nproperties:\n  city: string\n")
        p.write("types/OrderId.yaml", "name: OrderId\ntype: u64\nminimum: 1\n")
        spec = p.write(f"models/{name}.yaml", yaml)
        _run("models", spec, "-o", p.out, "--namespace", "demo")
        self.model_impl = (p.out / f"{name}.cpp").read_text()
        self.templates = (p.out / f"{name}Validator.tpp").read_text()
        return ((p.out / f"{name}.hpp").read_text(), (p.out / f"{name}Validator.hpp").read_text(),
                (p.out / f"{name}Validator.cpp").read_text())

    def _order(self):
        return self._generate("Order", """
            name: Order
            type: object
            properties:
              id: OrderId
              count: u32
              to: Place
              tags: array<string>
              from: optional<Place>
              back:
                type: Place
                nullable: true
              note: optional<string>
            """)

    def test_fields_has_the_member_types_in_the_specs_order(self):
        model, _, _ = self._order()
        self.assertIn("    struct Fields {\n"
                      "        demo::OrderId id;\n"
                      "        uint32_t count;\n"
                      "        Place to;\n"
                      "        std::vector<std::string> tags = {};\n"
                      "        std::optional<Place> from = std::nullopt;\n"
                      "        std::optional<Place> back = std::nullopt;\n"
                      "        std::optional<std::string> note = std::nullopt;\n"
                      "    };\n", model)

    def test_required_fields_have_no_default(self):
        model, _, _ = self._order()
        start = model.index("struct Fields {")
        fields = model[start:model.index("    };", start)]
        for required in ("demo::OrderId id;", "uint32_t count;", "Place to;"):
            self.assertIn(f"        {required}\n", fields, "no default: left out, a strong type or model doesn't compile")

    def test_create_takes_fields_and_fields_gives_them_back(self):
        model, validator, impl = self._order()
        self.assertIn("    static CreateResult create(const Order::Fields& fields) noexcept;\n", validator)
        self.assertIn("OrderValidator::CreateResult OrderValidator::create(const Order::Fields& fields) noexcept\n{\n"
                      "    OrderValidator validator;\n"
                      "    return validator.createFromMemory(fields.id, fields.count, fields.to, fields.tags, fields.from, "
                      "fields.back, fields.note);\n}\n", impl)
        self.assertIn("    Fields fields() const noexcept;\n", model)
        self.assertIn("Order::Fields Order::fields() const noexcept\n"
                      "{\n    return Fields{id_, count_, to_, tags_, from_, back_, note_};\n}\n", self.model_impl)
        self.assertIn('#include "Order.hpp"\n\nclass OrderValidator', validator, "Fields is named, so the model comes first")

    def test_a_model_with_one_field_takes_a_braced_list_as_fields(self):
        _, validator, impl = self._generate("Tagged", "name: Tagged\ntype: object\nproperties:\n  tags: array<string>\n")
        self.assertIn("    template <typename Value>\n    static CreateResult create(Value&& tags) noexcept;\n", validator)
        self.assertNotIn("enable_if", validator)
        # By value: a Fields variable goes here, not to the template (a tie goes to the plain function).
        self.assertIn("    static CreateResult create(Tagged::Fields fields) noexcept;\n", validator)
        self.assertIn("TaggedValidator::CreateResult TaggedValidator::create(Tagged::Fields fields) noexcept\n", impl)
        self.assertIn("    return validator.createFromMemory(std::forward<Value>(tags));\n", self.templates)
        self.assertNotIn("TaggedValidator::create(const std::vector", impl, "create(value) is a template, in the .tpp")

    def test_a_model_without_fields_has_empty_fields(self):
        model, validator, impl = self._generate("Ping", "name: Ping\ntype: object\nproperties: {}\n")
        self.assertIn("    struct Fields {\n    };\n", model)
        self.assertIn("Ping::Fields Ping::fields() const noexcept\n{\n    return Fields{};\n}\n", self.model_impl)
        self.assertIn("    static CreateResult create() noexcept;\n", validator)
        self.assertIn("PingValidator::create(const Ping::Fields& /*fields*/) noexcept", impl)
        self.assertIn("PingValidator::createFromReader(boxpp::DataReader& /*reader*/) noexcept", impl)

    def test_a_field_named_fields_is_an_error(self):
        p = _Protocol()
        self.addCleanup(p.close)
        spec = p.write("models/Form.yaml", "name: Form\ntype: object\nproperties:\n  fields: array<string>\n")
        result = _boxpp("models", spec, "-o", p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("a field can't be named 'fields': every model has fields()", result.stderr)
        self.assertFalse((p.out / "Form.hpp").exists())


class TestUpcasts(unittest.TestCase):
    """A derived model's validator has `static Ancestor toAncestor(const Model&) noexcept` for every
    ancestor up its `type:` chain: the ancestor by value, built through the ancestor's validator from
    the model's values; a failure is a programming error (boxpp::fatal), never a null."""

    def _generate(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/AccountId.yaml", "name: AccountId\ntype: u64\nminimum: 1\n")
        p.write("models/MoneyConfig.yaml", "name: MoneyConfig\ntype: object\nproperties:\n  currency: string\n")
        p.write("models/Account.yaml", "name: Account\ntype: MoneyConfig\nproperties:\n  id: u64\n")
        p.write("models/AccountBalance.yaml",
                "name: AccountBalance\ntype: Account\nproperties:\n  id: AccountId\n  balance: i64\n")
        p.write("models/AccountData.yaml", "name: AccountData\ntype: AccountBalance\nproperties:\n  version: u32\n")
        specs = [p.spec / "models" / f"{n}.yaml" for n in ("MoneyConfig", "Account", "AccountBalance", "AccountData")]
        _run("models", *specs, "-o", p.out, "--namespace", "demo")
        return lambda name: ((p.out / f"{name}Validator.hpp").read_text(), (p.out / f"{name}Validator.cpp").read_text())

    def test_every_ancestor_has_an_upcast_by_value(self):
        validator, _ = self._generate()("AccountData")
        for ancestor in ("AccountBalance", "Account", "MoneyConfig"):
            self.assertIn(f"    static {ancestor} to{ancestor}(const AccountData& model) noexcept;\n", validator)
            self.assertIn(f'#include "{ancestor}Validator.hpp"\n', validator)
        self.assertNotIn("std::shared_ptr<AccountBalance>", validator)
        self.assertLess(validator.index("toAccountBalance("), validator.index("toAccount("), "parent first")
        self.assertLess(validator.index("toAccount("), validator.index("toMoneyConfig("), "then up the chain")

    def test_an_upcast_builds_the_ancestor_from_its_fields(self):
        _, impl = self._generate()("AccountData")
        self.assertIn("#include <boxpp/Fatal.hpp>\n", impl)
        self.assertIn("MoneyConfig AccountDataValidator::toMoneyConfig(const AccountData& model) noexcept\n{\n"
                      "    const MoneyConfigValidator::CreateResult result = MoneyConfigValidator::create(MoneyConfig::Fields{\n"
                      "        model.currency(),\n"
                      "    });\n"
                      "    if (result.model) {\n"
                      "        return *result.model;\n"
                      "    }\n"
                      "    boxpp::fatal(\"AccountDataValidator::toMoneyConfig: a valid AccountData is not a valid "
                      "MoneyConfig: \" +\n"
                      "                 result.error.value_or(\"no model\"));\n"
                      "}\n", impl)
        # Account's id is a u64, narrowed to AccountId below it: two levels up it is the u64 again.
        self.assertIn("    const AccountValidator::CreateResult result = AccountValidator::create(Account::Fields{\n"
                      "        model.currency(),\n"
                      "        (model.id()).value(),\n"
                      "    });\n", impl)
        self.assertIn("    const AccountBalanceValidator::CreateResult result = AccountBalanceValidator::create(AccountBalance::Fields{\n"
                      "        model.currency(),\n"
                      "        model.id(),\n"
                      "        model.balance(),\n"
                      "    });\n", impl)

    def test_an_array_of_strong_values_is_converted_in_a_loop(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/AccountId.yaml", "name: AccountId\ntype: u64\nminimum: 1\n")
        p.write("models/Group.yaml", "name: Group\ntype: object\nproperties:\n  ids: array<u64>\n")
        team = p.write("models/Team.yaml", "name: Team\ntype: Group\nproperties:\n  ids: array<AccountId>\n")
        _run("models", p.spec / "models" / "Group.yaml", team, "-o", p.out, "--namespace", "demo")
        impl = (p.out / "TeamValidator.cpp").read_text()
        self.assertIn("    std::vector<uint64_t> idsValues;\n"
                      "    idsValues.reserve(model.ids().size());\n"
                      "    for (const auto& element : model.ids()) {\n"
                      "        idsValues.push_back((element).value());\n"
                      "    }\n", impl)
        self.assertIn("create(Group::Fields{\n        idsValues,\n    });", impl)
        self.assertNotIn("[&]", impl)   # no immediately-invoked lambda

    def test_one_level_has_one_upcast_and_a_root_none(self):
        files = self._generate()
        validator, _ = files("Account")
        self.assertIn("    static MoneyConfig toMoneyConfig(const Account& model) noexcept;\n", validator)
        self.assertEqual(re.findall(r"static \w+ to\w+\(const Account& model\)", validator),
                         ["static MoneyConfig toMoneyConfig(const Account& model)"])
        root, root_impl = files("MoneyConfig")
        self.assertNotIn(" toMoneyConfig(", root)
        self.assertNotIn("boxpp/Fatal.hpp", root_impl)


class TestEnumArrays(unittest.TestCase):
    """`array<SomeEnum>` is a std::vector of the enum, each element read and written like a scalar
    field of the enum."""

    def _generate(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("enums/Level.yaml", "name: Level\ntype: integer_enum\nvalues:\n  - Low: 1\n  - High: 2\n")
        p.write("enums/Color.yaml", "name: Color\ntype: string_enum\nvalues: [Red, Green]\n")
        spec = p.write("models/Palette.yaml", """
            name: Palette
            type: object
            properties:
              colors: array<Color>
              levels: optional<array<Level>>
            """)
        _run("models", spec, "-o", p.out, "--namespace", "demo")
        return ((p.out / "Palette.hpp").read_text(), (p.out / "PaletteValidator.hpp").read_text(),
                (p.out / "PaletteValidator.cpp").read_text())

    def test_an_array_of_enums_is_a_vector_of_the_enum(self):
        model, validator, _ = self._generate()
        self.assertIn("    const std::vector<demo::Color>& colors() const noexcept;\n", model)
        self.assertIn("    const std::optional<std::vector<demo::Level>>& levels() const noexcept;\n", model)
        self.assertIn('#include "enums/Color.hpp"\n', model)
        self.assertIn('#include "enums/Level.hpp"\n', model)
        self.assertNotIn("ColorValidator", model + validator, "not an array of models")
        self.assertNotIn("LevelValidator", model + validator)

    def test_elements_are_read_like_a_scalar_enum_field(self):
        _, _, impl = self._generate()
        self.assertIn('elementReader->getStringField("value", raw)', impl)
        self.assertIn("demo::fromString<demo::Color>(*raw)", impl)
        self.assertIn('elementReader->getInt64Field("value", raw)', impl)
        self.assertIn("demo::fromInt<demo::Level>(", impl)
        self.assertIn('errors.add("[colors][" + std::to_string(i) + "] has invalid enum value: " + *raw);', impl)
        self.assertIn('errors.add("[levels][" + std::to_string(i) + "] has invalid enum value: " + std::to_string(*raw));', impl)
        self.assertIn('if (const std::optional<std::string> sizeError = reader.getArrayFieldSize("colors", arraySize); '
                      'sizeError.has_value()) {', impl,
                      "a required array must be there")

    def test_elements_are_written_as_names_and_numbers(self):
        _, _, impl = self._generate()
        self.assertIn('items.add(std::string(demo::toString(element).value_or("")));', impl)
        self.assertIn("for (const auto& element : *model.levels()) {\n            items.add(element);", impl)

    def test_create_refuses_a_value_the_enum_does_not_have(self):
        _, _, impl = self._generate()
        self.assertIn("if (!demo::toString(element).has_value()) {", impl)


class TestExcept(unittest.TestCase):
    """`except: [..]` reaches every validator: the strong type's and a model field's."""

    def test_a_strong_type_and_a_field_reject_their_exceptions(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/NonZeroCents.yaml", "name: NonZeroCents\ntype: i64\nminimum: -100\nmaximum: 100\nexcept: [0]\n")
        _run("types", p.spec / "types", "-o", p.out / "types", "--namespace", "demo")
        header = (p.out / "types" / "NonZeroCents.hpp").read_text()
        impl = (p.out / "types" / "NonZeroCents.cpp").read_text()
        self.assertIn("false, false, std::vector<int64_t>{static_cast<int64_t>(0ll)}", impl)
        self.assertIn("except [0]", header)
        model = p.write("models/Change.yaml", """
            name: Change
            type: object
            properties:
              amount:
                type: NonZeroCents
              level:
                type: i32
                except: [3, 1]
            """)
        _run("models", model, "-o", p.out)
        validator = (p.out / "ChangeValidator.hpp").read_text()
        self.assertIn("std::vector<int64_t>{0}", validator)
        self.assertIn("std::vector<int32_t>{1, 3}", validator)


class TestStrongTypes(unittest.TestCase):
    """A strong type is four files: the class declared and defined, and its std::hash declared and
    defined (included only where the type keys an unordered container)."""

    def test_the_class_and_its_hash_are_files_of_their_own(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/NoteId.yaml", "name: NoteId\ntype: u64\nminimum: 1\n")
        _run("types", p.spec / "types", "-o", p.out, "--namespace", "demo")
        self.assertEqual(sorted(f.name for f in p.out.iterdir()),
                         ["NoteId.cpp", "NoteId.hpp", "NoteIdHash.cpp", "NoteIdHash.hpp"])
        header = (p.out / "NoteId.hpp").read_text()
        self.assertNotRegex(header, r"noexcept\s*(:|\{)")   # declarations only
        self.assertNotIn("struct std::hash", header)
        self.assertIn("  explicit NoteId(value_type value) noexcept;\n", header)
        impl = (p.out / "NoteId.cpp").read_text()
        self.assertIn("boxpp::ValueResult<NoteId> NoteId::create(value_type value) noexcept\n{\n", impl)
        self.assertIn("NoteId::NoteId(value_type value) noexcept\n  : value_(std::move(value))\n{\n}\n", impl)
        hash_header = (p.out / "NoteIdHash.hpp").read_text()
        self.assertIn('#include "NoteId.hpp"', hash_header)
        self.assertIn("struct std::hash<demo::NoteId>\n{\n  std::size_t operator()(const demo::NoteId& key) const noexcept;\n};",
                      hash_header)
        self.assertIn("std::size_t std::hash<demo::NoteId>::operator()(const demo::NoteId& key) const noexcept\n{\n"
                      "  return std::hash<uint64_t>{}(key.value());\n}\n", (p.out / "NoteIdHash.cpp").read_text())
        listed = _run("types", p.spec / "types", "-o", p.out, "--namespace", "demo", "--list").split()
        self.assertEqual(sorted(Path(f).name for f in listed),
                         ["NoteId.cpp", "NoteId.hpp", "NoteIdHash.cpp", "NoteIdHash.hpp"])


    def test_every_strong_type_has_its_text(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/NoteId.yaml", "name: NoteId\ntype: u64\nminimum: 1\n")
        p.write("types/Tag.yaml", "name: Tag\ntype: string\nmaxLength: 8\n")
        p.write("types/Live.yaml", "name: Live\ntype: bool\n")
        p.write("types/Ratio.yaml", "name: Ratio\ntype: f64\n")
        _run("types", p.spec / "types", "-o", p.out, "--namespace", "demo")
        self.assertIn("  std::string toString() const noexcept;\n", (p.out / "NoteId.hpp").read_text())
        self.assertIn("std::string NoteId::toString() const noexcept\n{\n  return std::to_string(value_);\n}\n",
                      (p.out / "NoteId.cpp").read_text())
        self.assertIn("  return std::string(value_);\n", (p.out / "Tag.cpp").read_text())
        self.assertIn('  return value_ ? "true" : "false";\n', (p.out / "Live.cpp").read_text())
        ratio = (p.out / "Ratio.cpp").read_text()
        self.assertIn("std::to_chars(digits.data(), digits.data() + digits.size(), value_)", ratio)
        self.assertIn("#include <charconv>", ratio)


class TestStrongNumbers(unittest.TestCase):
    """A number-based strong type gets its root's arithmetic (boxpp::StrongNumber) and its line."""

    def test_numbers_list_their_line_and_text_does_not(self):
        p = _Protocol()
        self.addCleanup(p.close)
        p.write("types/Cents.yaml", "name: Cents\ntype: i64\n")
        p.write("types/PositiveCents.yaml", "name: PositiveCents\ntype: Cents\nminimum: 1\n")
        p.write("types/Tag.yaml", "name: Tag\ntype: string\nmaxLength: 8\n")
        p.write("types/Wait.yaml", "name: Wait\ntype: ms\n")
        _run("types", p.spec / "types", "-o", p.out / "types", "--namespace", "demo")
        positive = (p.out / "types" / "PositiveCents.hpp").read_text()
        self.assertIn("class Cents;", positive)
        self.assertIn("class PositiveCents final : public boxpp::StrongNumber", positive)
        self.assertIn("using lineage    = boxpp::TypeList<PositiveCents, Cents>;", positive)
        self.assertIn("#include <boxpp/types/StrongNumber.hpp>", positive)
        cents = (p.out / "types" / "Cents.hpp").read_text()
        self.assertIn("using lineage    = boxpp::TypeList<Cents>;", cents)
        for text in ("Tag", "Wait"):
            header = (p.out / "types" / f"{text}.hpp").read_text()
            self.assertNotIn("StrongNumber", header)
            self.assertNotIn("lineage", header)


class TestProto(unittest.TestCase):
    def setUp(self):
        self.p = _Protocol()
        self.addCleanup(self.p.close)
        self.p.write("enums/Level.yaml", "name: Level\ntype: integer_enum\nvalues:\n  - Low: 1\n  - High: 2\n")
        self.p.write("enums/Color.yaml", "name: Color\ntype: string_enum\nvalues: [Red, Green]\n")
        self.p.write("models/Address.yaml", "name: Address\ntype: object\nproperties:\n  city:\n    type: string\n")

    def test_models_are_messages_and_enums_their_wire_type(self):
        spec = self.p.write("models/Person.yaml", """
            name: Person
            type: object
            properties:
              home:
                type: Address
              past:
                type: optional<array<Address>>
              level:
                type: Level
              color:
                type: optional<Color>
            """)
        _run("proto", spec, "-o", self.p.out, "--namespace", "demo")
        proto = (self.p.out / "Person.proto").read_text()
        self.assertIn('import "Address.proto";', proto)
        self.assertIn("Address home = 1;", proto)
        self.assertIn("repeated Address past = 2;", proto)
        self.assertIn("int32 level = 3;", proto)
        self.assertIn("string color = 4;", proto)

    def test_a_model_from_the_models_root_is_shared(self):
        spec = self.p.write("models/requests/Move.yaml", """
            name: Move
            type: object
            properties:
              to:
                type: Address
            """)
        _run("proto", spec, "-o", self.p.out)
        proto = (self.p.out / "Move.proto").read_text()
        self.assertIn('import "Address.proto";', proto)
        self.assertIn("Address to = 1;", proto)

    def test_a_model_from_a_sibling_folder_is_an_error(self):
        self.p.write("models/rmq/Parcel.yaml", "name: Parcel\ntype: object\nproperties:\n  weight:\n    type: integer\n")
        spec = self.p.write("models/requests/Ship.yaml", """
            name: Ship
            type: object
            properties:
              parcel:
                type: Parcel
            """)
        result = _boxpp("proto", spec, "-o", self.p.out)
        self.assertEqual(result.returncode, 1)
        self.assertIn("is a model in another folder", result.stderr)


_SERVICE = """
    name: ItemService
    type: service
    resources:
      http: [main]

    http/main/get/items/{id}:
      headers: [x-request-id]
      query: ItemRef
      responses:
        200: json::Item
        404: json::Error
      auth: key(header x-api-key)

    http/main/put/items:
      operationId: handlePutItem
      body: json::Item
      responses:
        200: json::Item
      auth: key(query access_key)

    http/main/patch/items:
      operationId: handlePatchItem
      body: json::Item
      responses:
        204: none
      auth: key(bearer)

    http/main/delete/items/{id}:
      operationId: handleDeleteItem
      query: ItemRef
      responses:
        204: none
      auth: jwt(bearer)
    """


class TestServiceAndClients(unittest.TestCase):
    def setUp(self):
        self.p = _Protocol()
        self.addCleanup(self.p.close)
        self.p.write("models/Item.yaml", "name: Item\ntype: object\nproperties:\n  id:\n    type: u64\n")
        self.p.write("models/ItemRef.yaml", """
            name: ItemRef
            type: object
            properties:
              id:
                type: uuid
              page:
                type: optional<u32>
            """)
        self.spec = self.p.write("service/ItemService.yaml", _SERVICE)

    def test_header_models_named_by_the_service_generator(self):
        # The GET has no operationId: its default name and its header model
        # agree between the service generator, the headers generator and CMake.
        listed = _run("service-headers", self.spec, "--list").strip()
        self.assertEqual(listed, "HttpMainGetItemsIdHeaders")
        spec = svc.load_service_spec(self.spec)
        ops = {op["key"]: op for op in svc.http_operations(spec)}
        self.assertEqual(ops["http/main/get/items/{id}"]["headersModel"], listed)
        self.assertEqual(svc.headers_model_name("handleHandlerX"), "HandlerXHeaders")

    def test_the_service_lists_its_files(self):
        out = self.p.out
        listed = [Path(f).relative_to(out).as_posix() for f in
                  _run("service", self.spec, "-o", out, "--namespace", "demo", "--list").split()]
        self.assertFalse(out.joinpath("ItemServiceBase.hpp").exists(), "--list writes nothing")
        self.assertIn("ItemServiceBase.hpp", listed)
        self.assertIn("ItemServiceBase.cpp", listed)
        self.assertNotIn("ItemService.hpp", listed)   # the service's own class, written by its team
        _run("service", self.spec, "-o", out, "--namespace", "demo")
        self.assertEqual(sorted(listed), sorted(f.relative_to(out).as_posix() for f in out.rglob("*") if f.is_file()))
        results = [f for f in listed if f.startswith("results/")]
        self.assertTrue(results)
        self.assertTrue(all(f.endswith(("Result.hpp", "Result.cpp")) for f in results))

    def test_every_service_file_starts_with_the_banner(self):
        out = self.p.out
        _run("service", self.spec, "-o", out, "--namespace", "demo")
        files = sorted(out.rglob("*.?pp"))
        self.assertGreater(len(files), 3)
        for f in files:
            self.assertEqual(f.read_text().splitlines()[0],
                             "// Generated by boxpp service from ItemService.yaml — DO NOT EDIT", f.name)

    def test_the_generated_class_is_the_base_of_the_written_one(self):
        # `name: ItemService` generates ItemServiceBase; the team writes ItemService on top of it.
        out = self.p.out
        _run("service", self.spec, "-o", out, "--namespace", "demo")
        header = (out / "ItemServiceBase.hpp").read_text()
        self.assertIn("class ItemServiceBase : public boxpp::BaseService {", header)
        self.assertIn("using GeneratedBase = ItemServiceBase;", header)
        # Only the written class can be built: the constructor is protected, onInit()/onShutdown()
        # stay BaseService's pure virtuals.
        # Built from its settings model (valid by construction: main() reads the settings JSON into it).
        self.assertIn(" protected:\n  explicit ItemServiceBase(const ItemServiceSettingsBase& settings) noexcept;", header)
        self.assertIn("  using SettingsModel = ItemServiceSettingsBase;", header)
        self.assertNotIn("onInit() noexcept", header)
        self.assertNotIn("onShutdown() noexcept", header)
        self.assertNotIn("Pistache::Rest::Request", header)   # no raw handler declarations
        impl = (out / "ItemServiceBase.cpp").read_text()
        self.assertIn('#include "generated/cpp/service/ItemService/ItemServiceBase.hpp"', impl)
        self.assertIn("ItemServiceBase::ItemServiceBase(const ItemServiceSettingsBase& settings) noexcept", impl)
        self.assertIn("    : BaseService(getResources(settings))", impl)
        self.assertIn("boxpp::registeredRoutes<ItemServiceBase, boxpp::HttpRoute>()", impl)
        for endpoint in (out / "endpoints").glob("*.hpp"):
            with self.subTest(endpoint=endpoint.name):
                self.assertIn('#include "generated/cpp/service/ItemService/ItemServiceBase.hpp"', endpoint.read_text())

    def test_every_result_answers_an_outcome_and_a_failure(self):
        out = self.p.out
        _run("service", self.spec, "-o", out, "--namespace", "demo")
        results = out / "results"
        # A model 2xx: ServiceResult<Model>; a declared json::Error status answers its failure kind.
        get_header = (results / "HttpMainGetItemsIdResult.hpp").read_text()
        get_impl = (results / "HttpMainGetItemsIdResult.cpp").read_text()
        self.assertIn("static HttpMainGetItemsIdResult of(const boxpp::ServiceResult<Item>& outcome) noexcept;", get_header)
        self.assertIn("static HttpMainGetItemsIdResult ofError(const boxpp::ServiceError& failure) noexcept;", get_header)
        self.assertIn('#include <boxpp/service/ServiceResult.hpp>', get_header)
        self.assertIn("    return ok(*outcome.value);", get_impl)
        self.assertIn("    return ofError(*outcome.error);", get_impl)
        self.assertIn("const std::uint16_t status = boxpp::errorStatus(failure.type());", get_impl)
        self.assertIn("  if (status == 404)\n  {\n    return notFound(failure.message(), failure.code());\n  }", get_impl)
        self.assertIn('return internalError("failed: " + boxpp::errorText(failure));', get_impl)
        # A `none` 2xx: ServiceResult<void>; no declared error status: every failure is boxpp's 500.
        patch_header = (results / "PatchItemResult.hpp").read_text()
        patch_impl = (results / "PatchItemResult.cpp").read_text()
        self.assertIn("static PatchItemResult of(const boxpp::ServiceResult<void>& outcome) noexcept;", patch_header)
        self.assertIn("  return noContent();", patch_impl)
        self.assertNotIn("errorStatus", patch_impl)
        # Every Result has boxpp's 500, a model 2xx or not.
        self.assertIn("static PatchItemResult internalError(const std::string& detail) noexcept;", patch_header)
        self.assertNotIn("unsendable", patch_header + get_header)

    def test_a_list_2xx_is_an_outcome_of_a_vector(self):
        spec = self.p.write("service/ListItems.yaml", """
            name: ListItems
            type: service
            resources:
              http: [main]

            http/main/get/items:
              operationId: handleListItems
              responses:
                200: json::array<Item>
                409: json::Error
                503: none
            """)
        _run("service", spec, "-o", self.p.out, "--namespace", "demo")
        header = (self.p.out / "results/ListItemsResult.hpp").read_text()
        impl = (self.p.out / "results/ListItemsResult.cpp").read_text()
        self.assertIn("static ListItemsResult of(const boxpp::ServiceResult<std::vector<Item>>& outcome) noexcept;", header)
        self.assertIn("(here: 409, 503)", header)
        self.assertIn("  if (status == 409)\n  {\n    return conflict(failure.message(), failure.code());\n  }", impl)
        self.assertIn("  if (status == 503)\n  {\n    return serviceUnavailable();\n  }", impl)

    def test_cpp_client(self):
        _run("cpp-client", self.spec, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        # One class per HTTP server, declared and defined apart
        self.assertEqual(sorted(f.name for f in self.p.out.glob("*Client.*")),
                         ["ItemServiceMainClient.cpp", "ItemServiceMainClient.hpp"])
        header = (self.p.out / "ItemServiceMainClient.hpp").read_text()
        self.assertIn("class ItemServiceMainClient {", header)
        self.assertNotRegex(header, r"noexcept\s*\{")   # declarations only
        self.assertNotIn("Validator.hpp", header)   # only the .cpp writes and reads models
        client = (self.p.out / "ItemServiceMainClient.cpp").read_text()
        self.assertIn('#include "ItemServiceMainClient.hpp"', client)
        self.assertIn('#include "generated/cpp/models/ItemRefValidator.hpp"', client)
        # A uuid path parameter is unwrapped and percent-encoded; the query
        # string leaves out what the path already carries.
        self.assertIn('"/items/" + urlEncode(queryModel.id().value())', client)
        self.assertIn('buildQueryString<ItemRef, ItemRefValidator>(queryModel, {"id"})', client)
        # A request model is taken as its Fields and built by the client: a value its validator
        # refuses is the call's error, named after the parameter, nothing sent. A boxpp service's client
        # answers it as 400, what the server would say (a third party's: 0).
        self.assertIn("httpMainGetItemsId(const ItemRef::Fields& query, std::optional<std::string> xRequestId = std::nullopt) const noexcept;", header)
        self.assertIn("putItem(const Item::Fields& request) const noexcept;", header)
        self.assertIn("const boxpp::CreateResult<ItemRef> queryResult = ItemRefValidator::create(query);", client)
        self.assertIn('return { nullptr, "query: " + queryResult.error.value_or("invalid"), 400 };', client)
        self.assertIn("const ItemRef& queryModel = *queryResult.model;", client)
        self.assertIn('Validator::write<nlohmann::json>(requestModel, "application/json")', client)
        self.assertIn('return { "request: " + requestResult.error.value_or("invalid"), 400 };', client)  # no response model
        # A boxpp service's client answers ServiceClientResult, which the result macros read.
        self.assertIn("#include <boxpp/client/ServiceClientResult.hpp>", header)
        self.assertIn("boxpp::ServiceClientResult<Item> ", header)
        self.assertNotIn("boxpp::ClientResult<", header)
        # Works without the service: the JSON writer is registered before use.
        self.assertIn("boxpp::ensureNlohmannJsonWriterRegistered();", client)
        self.assertIn("transport_->put(url", client)
        self.assertIn("transport_->patch(url", client)
        self.assertIn("transport_->remove(url, headers, timeoutMs_)", client)   # `delete` is a keyword
        # The credential goes where each endpoint's `auth:` says: a header, a query parameter,
        # authorization: Bearer with the key or a token of the JWT provider.
        self.assertIn("// GET /items/{id}  [auth: key(header x-api-key)]", header)
        self.assertIn('std::map<std::string, std::string> headers = credentialHeader("x-api-key", apiKey_);', client)
        self.assertIn('headers.insert_or_assign("x-request-id", *xRequestId);', client)
        self.assertIn('const std::string url = withCredentialParameter(baseUrl_ + std::string("/items"), "access_key", apiKey_);', client)
        self.assertIn('const std::map<std::string, std::string> headers = credentialHeader("authorization", bearer(apiKey_));', client)
        self.assertIn('const std::map<std::string, std::string> headers = credentialHeader("authorization", bearer(jwtToken()));', client)
        self.assertIn("using JwtProvider = std::function<std::string()>;", header)
        # Built from its settings (and, with a `jwt(…)` endpoint, a JWT provider); immutable after that, so
        # const methods, safe from every thread.
        self.assertIn("ItemServiceMainClient(std::shared_ptr<boxpp::HttpTransport> transport, const ClientSettings& settings, "
                      "JwtProvider jwtProvider) noexcept;", header)
        self.assertIn("#include <settings/ClientSettings.hpp>", header)
        self.assertIn("    const std::string apiKey_;\n", header)
        self.assertIn("    , apiKey_(settings.apiKey().value_or(\"\"))", client)
        self.assertIn("    , timeoutMs_(settings.timeout())", client)
        listed = _run("cpp-client", self.spec, "-o", self.p.out, "--list").split()
        self.assertEqual(listed, [str(self.p.out / name) for name in (
            "ItemServiceMainClient.hpp", "ItemServiceMainClient.cpp",
            "ItemServiceMainAtLeastOnce.hpp", "ItemServiceMainAtLeastOnce.cpp",
            "ItemServiceMainSender.hpp", "ItemServiceMainSender.cpp")])
        self.assertEqual(sorted(listed), sorted(str(f) for f in self.p.out.glob("ItemServiceMain*")))

    def test_cpp_client_at_least_once(self):
        # tx.atLeastOnce(client) returns <C>AtLeastOnce: the client's endpoints with its parameters,
        # writing the call (body, query, path, headers as JSON) through a boxpp::OutboxWriter instead of
        # sending it; never a credential.
        _run("cpp-client", self.spec, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        client = (self.p.out / "ItemServiceMainClient.hpp").read_text()
        self.assertIn("class ItemServiceMainAtLeastOnce;", client)
        self.assertIn("    using AtLeastOnce = ItemServiceMainAtLeastOnce;", client)
        self.assertIn('    static constexpr std::string_view kName = "ItemService/main";', client)
        header = (self.p.out / "ItemServiceMainAtLeastOnce.hpp").read_text()
        impl = (self.p.out / "ItemServiceMainAtLeastOnce.cpp").read_text()
        self.assertIn("ItemServiceMainAtLeastOnce(boxpp::OutboxWriter& writer, std::optional<std::string> orderingKey) noexcept;", header)
        self.assertIn("std::optional<boxpp::ServiceError> httpMainGetItemsId(const ItemRef::Fields& query, "
                      "std::optional<std::string> xRequestId = std::nullopt) const noexcept;", header)
        self.assertIn("std::optional<boxpp::ServiceError> putItem(const Item::Fields& request) const noexcept;", header)
        self.assertNotRegex(header, r"noexcept\s*\{")
        self.assertIn('return boxpp::badRequest("query: " + queryResult.error.value_or("invalid"));', impl)
        self.assertIn('call.emplace("query", *queryWritten.data);', impl)
        self.assertIn('call.emplace("body", *requestWritten.data);', impl)
        self.assertIn('headers.emplace("x-request-id", *xRequestId);', impl)
        self.assertIn('return write("putItem", call.dump(', impl)
        self.assertIn("std::string(ItemServiceMainClient::kName), std::string(endpoint), request, orderingKey_", impl)
        self.assertNotIn("apiKey", header + impl)
        self.assertNotIn("namespace {", impl)   # unity builds: members only
        # The sender reads a stored call back into the request models and calls the client; the verdict
        # is boxpp's default from the status (no 207 here, so no Verdicts).
        sender = (self.p.out / "ItemServiceMainSender.hpp").read_text()
        sent = (self.p.out / "ItemServiceMainSender.cpp").read_text()
        self.assertIn("class ItemServiceMainSender final : public boxpp::OutboxSender {", sender)
        self.assertIn("ItemServiceMainSender(const ItemServiceMainClient& client) noexcept;", sender)
        self.assertIn('    if (call.endpoint() == "putItem") {\n        return sendPutItem(request);\n    }', sent)
        self.assertIn("ItemRefValidator::create<boxpp::NlohmannJsonReader>(queryJson->dump(", sent)
        self.assertIn('const std::optional<std::string> xRequestId = headerOf(request, "x-request-id");', sent)
        self.assertIn("client_.httpMainGetItemsId(query, xRequestId);", sent)
        self.assertIn("return boxpp::deliveryOf(answer.statusCode, answer.error);", sent)
        self.assertIn("static std::optional<std::string> headerOf(const nlohmann::json& request, const char* name) noexcept;", sender)
        self.assertNotIn("namespace {", sent)
        self.assertFalse((self.p.out / "ItemServiceMainVerdicts.hpp").exists())

    def test_cpp_client_at_least_once_refuses_what_isnt_idempotent_and_asks_a_207_for_a_verdict(self):
        spec = self.p.write("service/Ledgerish.yaml", """
            name: Ledgerish
            type: service
            resources:
              http: [admin]

            http/admin/post/items/approve:
              operationId: handleApprove
              body: json::array<Item>
              responses:
                207: json::array<ItemRef>

            http/admin/post/items/charge:
              operationId: handleCharge
              body: json::Item
              idempotent: false
              responses:
                200: json::Item
            """)
        _run("cpp-client", spec, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        header = (self.p.out / "LedgerishAdminAtLeastOnce.hpp").read_text()
        impl = (self.p.out / "LedgerishAdminAtLeastOnce.cpp").read_text()
        # Not idempotent: calling it at least once doesn't compile.
        self.assertIn("std::optional<boxpp::ServiceError> charge(const Item::Fields& request) const noexcept = delete;", header)
        self.assertIn("idempotent: false", header)
        self.assertNotIn("::charge(", impl)
        self.assertIn("std::optional<boxpp::ServiceError> approve(const std::vector<Item::Fields>& request) const noexcept;", header)
        # A 207 carries refusals: the service's verdict decides, through the generated interface.
        verdicts = (self.p.out / "LedgerishAdminVerdicts.hpp").read_text()
        self.assertIn("virtual boxpp::Delivery getVerdictOf(const std::vector<ItemRef>& answer) const noexcept = 0;", verdicts)
        sender = (self.p.out / "LedgerishAdminSender.hpp").read_text()
        sent = (self.p.out / "LedgerishAdminSender.cpp").read_text()
        self.assertIn("LedgerishAdminSender(const LedgerishAdminClient& client, const LedgerishAdminVerdicts& verdicts) noexcept;", sender)
        self.assertIn("    if (answer.statusCode == 207) {\n        return answer.data ? verdicts_.getVerdictOf(*answer.data)", sent)
        self.assertNotIn("sendCharge", sender + sent)
        listed = _run("cpp-client", spec, "-o", self.p.out, "--list").split()
        self.assertIn(str(self.p.out / "LedgerishAdminVerdicts.hpp"), listed)

    def test_cpp_client_list_body_and_nested_models(self):
        # A query model in any folder under models/ is found, so its fields keep their types; a list
        # body is a list of Fields, each element built in order, a refused one named by its index.
        self.p.write("models/requests/deep/PageRef.yaml",
                     "name: PageRef\ntype: object\nproperties:\n  page:\n    type: u32\n")
        spec = self.p.write("service/ListService.yaml", """
            name: ListService
            type: service
            resources:
              http: [main]

            http/main/get/pages/{page}:
              operationId: handleGetPage
              query: PageRef
              responses:
                200: json::Item

            http/main/post/items:
              operationId: handlePostItems
              body: json::array<Item>
              responses:
                200: json::array<Item>
            """)
        _run("cpp-client", spec, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        header = (self.p.out / "ListServiceMainClient.hpp").read_text()
        client = (self.p.out / "ListServiceMainClient.cpp").read_text()
        # No `jwt(…)` endpoint: no JWT provider, built from its settings alone.
        self.assertIn("ListServiceMainClient(std::shared_ptr<boxpp::HttpTransport> transport, const ClientSettings& settings) noexcept;", header)
        self.assertNotIn("JwtProvider", header + client)
        self.assertIn('"/pages/" + urlEncode(std::to_string(queryModel.page()))', client)
        self.assertIn("postItems(const std::vector<Item::Fields>& request) const noexcept;", header)
        self.assertIn("const boxpp::CreateResult<Item> itemResult = ItemValidator::create(item);", client)
        self.assertIn('"request[" + std::to_string(index) + "]: " + itemResult.error.value_or("invalid")', client)
        self.assertIn("for (const auto& item : requestModels) {", client)

    def test_cpp_client_optional_response_and_third_party(self):
        # `200: json::optional<Model>` is a std::optional of the model, empty for null; a third party's spec
        # (`third_party: true`) gets ClientResult, which the result macros don't take, and 0 for a refused request.
        service = """
            name: {name}
            type: service
            {third_party}
            resources:
              http: [main]

            http/main/get/items/{{id}}:
              operationId: getItemLookup
              query: ItemRef
              responses:
                200: json::optional<Item>
            """
        ours = self.p.write("service/LookupService.yaml", service.format(name="LookupService", third_party=""))
        _run("cpp-client", ours, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        header = (self.p.out / "LookupServiceMainClient.hpp").read_text()
        client = (self.p.out / "LookupServiceMainClient.cpp").read_text()
        self.assertIn("boxpp::ServiceClientResult<std::optional<Item>> getItemLookup(const ItemRef::Fields& query) const noexcept;", header)
        self.assertIn("return parseJsonOptionalResponse<Item, ItemValidator>(response);", client)
        self.assertIn("if (body.is_null()) {", client)

        theirs = self.p.write("service/ProviderApi.yaml", service.format(name="ProviderApi", third_party="third_party: true"))
        _run("cpp-client", theirs, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")
        header = (self.p.out / "ProviderApiMainClient.hpp").read_text()
        client = (self.p.out / "ProviderApiMainClient.cpp").read_text()
        self.assertIn("#include <boxpp/client/ClientResult.hpp>", header)
        self.assertIn("boxpp::ClientResult<std::optional<Item>> getItemLookup(", header)
        self.assertNotIn("ServiceClientResult", header + client)
        self.assertIn('return { nullptr, "query: " + queryResult.error.value_or("invalid"), 0 };', client)

        wrong = self.p.write("service/WrongApi.yaml", service.format(name="WrongApi", third_party="third_party: yes please"))
        with self.assertRaisesRegex(Exception, r"`third_party:` is true \(a third party's API\) or left out"):
            _run("cpp-client", wrong, "-o", self.p.out, "--models", self.p.spec / "models", "--namespace", "demo")

        _run("js-client", ours, "-o", self.p.out, "--models", self.p.spec / "models")
        self.assertIn("Promise<ClientResult<Item | null>>", (self.p.out / "LookupServiceClient.ts").read_text())

    def test_cpp_client_field_text(self):
        cpp_client._type_registry = load_registry(str(self.spec))
        cpp_client._namespace = "demo"
        self.assertEqual(cpp_client._field_to_url_text("q.id()", "uuid"), "urlEncode(q.id().value())")
        self.assertEqual(cpp_client._field_to_url_text("q.n()", "u64"), "urlEncode(std::to_string(q.n()))")
        self.assertEqual(cpp_client._field_to_url_text("q.n()", "optional<u32>"),
                         "(q.n() ? urlEncode(std::to_string((*q.n()))) : std::string())")  # checked first
        self.assertEqual(cpp_client._field_to_url_text("q.on()", "bool"),
                         'urlEncode(std::string(q.on() ? "true" : "false"))')

    def test_ts_client(self):
        _run("js-client", self.spec, "-o", self.p.out, "--models", self.p.spec / "models")
        client = (self.p.out / "ItemServiceClient.ts").read_text()
        self.assertNotIn("PlayerPoolServiceClient", client)
        self.assertIn('ItemServiceMainClient.buildQueryString(queryParams as unknown as Record<string, unknown>, '
                      '["id"])', client)
        self.assertIn("this.transport.put(url, JSON.stringify(req)", client)
        self.assertIn("this.transport.patch(url, JSON.stringify(req)", client)
        self.assertIn("this.transport.delete(url, headers)", client)
        for verb in ("get", "delete", "post", "put", "patch"):
            self.assertIn(f"  {verb}(url: string", client)


if __name__ == "__main__":
    unittest.main()
