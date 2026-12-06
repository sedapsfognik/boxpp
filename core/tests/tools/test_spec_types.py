#!/usr/bin/env python3

"""Tests for tools/boxpp_codegen/spec/types.py — the derived-type registry.

    python3 -m unittest core/tests/tools/test_spec_types.py
"""

import os
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_codegen.spec.types import TypeSpecError, combine_patterns, load_registry, resolve_field_constraints  # noqa: E402

_FIXTURES = Path(__file__).resolve().parent.parent / "spec" / "types"


class _TempTypes:
    """A temporary spec/ tree with the given spec/types/*.yaml files."""

    def __init__(self, files):
        self.tmp = tempfile.TemporaryDirectory()
        self.types = Path(self.tmp.name) / "spec" / "types"
        self.types.mkdir(parents=True)
        for name, text in files.items():
            (self.types / name).write_text(textwrap.dedent(text), encoding="utf-8")

    def __enter__(self):
        return self.types

    def __exit__(self, *exc):
        self.tmp.cleanup()


def _load(files):
    with _TempTypes(files) as types_dir:
        return load_registry(str(types_dir))


class TestBoxppTypes(unittest.TestCase):
    def test_boxpp_ships_uuid_base64_timestamp_ms(self):
        reg = load_registry()
        self.assertEqual(reg.get("uuid").kind, "strong")
        self.assertEqual(reg.get("uuid").cpp_class, "Uuid")
        self.assertTrue(reg.get("uuid").is_boxpp)
        self.assertEqual(reg.get("base64").cpp_class, "Base64")
        self.assertEqual(reg.get("timestamp").kind, "representation")
        self.assertEqual(reg.get("timestamp").root, "i64")
        self.assertEqual(reg.get("ms").rep_type, "std::chrono::milliseconds")


class TestFixtures(unittest.TestCase):
    def setUp(self):
        self.reg = load_registry(str(_FIXTURES))

    def test_chain_and_inherited_constraints(self):
        t = self.reg.get("OrderId")
        self.assertEqual(t.chain, ["OrderId", "id", "u64"])
        self.assertEqual(t.minimum, 1)
        self.assertEqual(t.maximum, 1000000)
        self.assertEqual(t.kind, "strong")
        self.assertEqual(t.cpp_class, "OrderId")

    def test_lowercase_name_gets_a_pascal_class(self):
        self.assertEqual(self.reg.get("id").cpp_class, "Id")

    def test_patterns_accumulate(self):
        t = self.reg.get("ShortSlug")
        self.assertEqual(t.patterns, ["[a-z0-9-]+", "[a-z].*"])
        self.assertEqual(t.max_length, 8)
        self.assertEqual(t.min_length, 1)

    def test_derived_from_boxpp_strong_and_representation(self):
        self.assertEqual(self.reg.get("SessionId").root, "string")
        self.assertEqual(self.reg.get("SessionId").kind, "strong")
        deadline = self.reg.get("Deadline")
        self.assertEqual(deadline.value_cpp(self.reg), "std::chrono::system_clock::time_point")

    def test_field_can_narrow_but_not_widen(self):
        merged = resolve_field_constraints(self.reg, "Percent", {"maximum": 50}, "field")
        self.assertEqual(merged.maximum, 50)
        with self.assertRaisesRegex(TypeSpecError, "widens"):
            resolve_field_constraints(self.reg, "Percent", {"maximum": 200}, "field")

    def test_field_cpp_for_each_kind(self):
        strong = self.reg.field_cpp("UserId", "demo")
        self.assertEqual(strong["gen_type"], "demo::UserId")
        self.assertEqual(strong["include"], '"types/UserId.hpp"')
        self.assertEqual(strong["unwrap"], "{value}.value()")
        boxpp_own = self.reg.field_cpp("uuid", "demo")       # generated once into boxpp::, not per project
        self.assertEqual(boxpp_own["gen_type"], "boxpp::Uuid")
        self.assertEqual(boxpp_own["include"], "<boxpp/types/uuid.hpp>")
        self.assertEqual(boxpp_own["strong"], "boxpp::Uuid")
        rep = self.reg.field_cpp("ms", "demo")
        self.assertEqual(rep["gen_type"], "std::chrono::milliseconds")
        self.assertEqual(rep["strong"], "")


class TestErrors(unittest.TestCase):
    def test_cpp_class_is_not_supported(self):
        with self.assertRaisesRegex(TypeSpecError, "cpp.class' is not supported"):
            _load({"Token.yaml": "name: Token\ntype: string\ncpp:\n  class: my::Token\n  include: <my/token.hpp>\n"})

    def test_widening_minimum(self):
        with self.assertRaisesRegex(TypeSpecError, "minimum 0 widens"):
            _load({"id.yaml": "name: id\ntype: u64\nminimum: 1\n",
                   "Loose.yaml": "name: Loose\ntype: id\nminimum: 0\n"})

    def test_widening_max_length(self):
        with self.assertRaisesRegex(TypeSpecError, "maxLength 20 widens"):
            _load({"Code.yaml": "name: Code\ntype: string\nmaxLength: 10\n",
                   "LongCode.yaml": "name: LongCode\ntype: Code\nmaxLength: 20\n"})

    def test_unknown_parent(self):
        with self.assertRaisesRegex(TypeSpecError, "unknown parent type 'nope'"):
            _load({"A.yaml": "name: A\ntype: nope\n"})

    def test_cycle(self):
        with self.assertRaisesRegex(TypeSpecError, "cycle"):
            _load({"A.yaml": "name: A\ntype: B\n", "B.yaml": "name: B\ntype: A\n"})

    def test_string_constraint_on_a_number(self):
        with self.assertRaisesRegex(TypeSpecError, "needs a string type"):
            _load({"A.yaml": "name: A\ntype: u32\nmaxLength: 3\n"})

    def test_numeric_constraint_on_a_string(self):
        with self.assertRaisesRegex(TypeSpecError, "needs a numeric type"):
            _load({"A.yaml": "name: A\ntype: string\nminimum: 3\n"})

    def test_min_above_max(self):
        with self.assertRaisesRegex(TypeSpecError, "greater than"):
            _load({"A.yaml": "name: A\ntype: i32\nminimum: 5\nmaximum: 1\n"})

    def test_duplicate_name(self):
        with self.assertRaisesRegex(TypeSpecError, "already defined"):
            _load({"a1.yaml": "name: A\ntype: i32\n", "a2.yaml": "name: A\ntype: i64\n"})

    def test_cannot_redefine_boxpp_type(self):
        with self.assertRaisesRegex(TypeSpecError, "already defined"):
            _load({"uuid.yaml": "name: uuid\ntype: string\n"})

    def test_cannot_redefine_primitive(self):
        with self.assertRaisesRegex(TypeSpecError, "primitive"):
            _load({"u64.yaml": "name: u64\ntype: u32\n"})

    def test_bad_pattern(self):
        with self.assertRaisesRegex(TypeSpecError, "not a valid regex"):
            _load({"A.yaml": "name: A\ntype: string\npattern: \"[a-\"\n"})

    def test_large_u64_bounds_stay_exact(self):
        reg = _load({"Big.yaml": "name: Big\ntype: u64\nmaximum: 18446744073709551615\n"})
        self.assertEqual(reg.get("Big").maximum, 18446744073709551615)


class TestExcept(unittest.TestCase):
    """`except: [..]` — integer values the range allows but the type doesn't."""

    def test_except_is_kept_and_inherited(self):
        reg = _load({"Cents.yaml": "name: Cents\ntype: i64\nminimum: -100\nmaximum: 100\n",
                     "NonZeroCents.yaml": "name: NonZeroCents\ntype: Cents\nexcept: [0]\n",
                     "Odd.yaml": "name: Odd\ntype: NonZeroCents\nexcept: [2, 4]\n"})
        self.assertEqual(reg.get("Cents").excluded, [])
        self.assertEqual(reg.get("NonZeroCents").excluded, [0])
        self.assertEqual(reg.get("Odd").excluded, [0, 2, 4], "a derived type keeps its parent's and adds its own")

    def test_a_narrower_range_drops_what_it_already_rules_out(self):
        reg = _load({"NonZero.yaml": "name: NonZero\ntype: i32\nexcept: [0]\n",
                     "Positive.yaml": "name: Positive\ntype: NonZero\nminimum: 1\n"})
        self.assertEqual(reg.get("Positive").excluded, [])

    def test_a_field_adds_to_its_type(self):
        reg = _load({"NonZero.yaml": "name: NonZero\ntype: i32\nexcept: [0]\n"})
        merged = resolve_field_constraints(reg, "NonZero", {"except": [7]}, "field")
        self.assertEqual(merged.excluded, [0, 7])
        self.assertEqual(reg.get("NonZero").excluded, [0], "the type itself is unchanged")

    def test_outside_the_range_is_an_error(self):
        with self.assertRaisesRegex(TypeSpecError, "except 0 is outside the range \\[1, …\\], so it can never occur"):
            _load({"A.yaml": "name: A\ntype: u32\nminimum: 1\nexcept: [0]\n"})

    def test_only_integer_types(self):
        with self.assertRaisesRegex(TypeSpecError, "'except' needs an integer type"):
            _load({"A.yaml": "name: A\ntype: f64\nexcept: [0]\n"})
        with self.assertRaisesRegex(TypeSpecError, "'except' needs an integer type"):
            _load({"A.yaml": "name: A\ntype: string\nexcept: [0]\n"})

    def test_must_be_a_list_of_integers(self):
        with self.assertRaisesRegex(TypeSpecError, "non-empty list of integers"):
            _load({"A.yaml": "name: A\ntype: i32\nexcept: 0\n"})
        with self.assertRaisesRegex(TypeSpecError, "values must be integers"):
            _load({"A.yaml": "name: A\ntype: i32\nexcept: [zero]\n"})


class TestCombinePatterns(unittest.TestCase):
    def test_one_pattern_is_kept(self):
        self.assertEqual(combine_patterns(["a+"]), "a+")

    def test_several_patterns_all_must_match(self):
        import re
        p = combine_patterns(["[a-z]+", "a.*"])
        self.assertTrue(re.fullmatch(p, "abc"))
        self.assertFalse(re.fullmatch(p, "bcd"))
        self.assertFalse(re.fullmatch(p, "aB"))


if __name__ == "__main__":
    unittest.main()
