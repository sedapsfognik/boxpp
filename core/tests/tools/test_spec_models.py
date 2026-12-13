#!/usr/bin/env python3

"""Tests for tools/boxpp_codegen/spec/models.py — model derivation.

    python3 -m unittest core/tests/tools/test_spec_models.py
"""

import os
import re
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "..", "tools"))

from boxpp_codegen.spec.models import ModelSpecError, check_nesting, flatten_model, is_derived_model, load_spec  # noqa: E402
from boxpp_codegen.spec.types import load_registry  # noqa: E402

_MODELS = Path(__file__).resolve().parent.parent / "spec" / "models"

_ANIMAL = """
name: Animal
type: object
properties:
  id:
    type: u64
    minimum: 1
  name:
    type: string
    maxLength: 64
  legs:
    type: optional<u8>
  nickname:
    type: optional<string>
    nullable: false
  tags:
    type: array<string>
  kind:
    type: string
    enum: [cat, dog, bird]
"""


class _Spec:
    """A temporary spec/ tree with spec/models/*.yaml and spec/types/*.yaml."""

    def __init__(self, models, types=None):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name) / "spec"
        (root / "models").mkdir(parents=True)
        (root / "types").mkdir()
        for name, text in models.items():
            (root / "models" / name).write_text(textwrap.dedent(text), encoding="utf-8")
        for name, text in (types or {}).items():
            (root / "types" / name).write_text(textwrap.dedent(text), encoding="utf-8")
        self.root = root

    def flatten(self, model_file):
        path = self.root / "models" / model_file
        return flatten_model(path, load_registry(str(path)))

    def check_nesting(self, model_file):
        path = self.root / "models" / model_file
        check_nesting(path, load_registry(str(path)))

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.tmp.cleanup()


def _flatten_child(child_props, types=None):
    """Flatten `Child: type: Animal` with the given properties block."""
    child = "name: Child\ntype: Animal\nproperties:\n" + textwrap.indent(textwrap.dedent(child_props), "  ")
    with _Spec({"Animal.yaml": _ANIMAL, "Child.yaml": child}, types) as spec:
        return spec.flatten("Child.yaml")


class TestFixtures(unittest.TestCase):
    """core/tests/spec/models/{Animal,Dog,Puppy}.yaml"""

    def setUp(self):
        self.registry = load_registry(str(_MODELS / "Dog.yaml"))

    def test_dog_is_derived(self):
        import yaml
        self.assertTrue(is_derived_model(yaml.safe_load((_MODELS / "Dog.yaml").read_text())))
        self.assertFalse(is_derived_model(yaml.safe_load((_MODELS / "Animal.yaml").read_text())))

    def test_chain_and_field_order(self):
        puppy = flatten_model(_MODELS / "Puppy.yaml", self.registry)
        self.assertEqual(puppy.chain, ["Puppy", "Dog", "Animal"])
        self.assertEqual(puppy.parent, "Dog")
        self.assertEqual(list(puppy.data["properties"]),
                         ["id", "name", "legs", "nickname", "born_at", "home", "breed", "friends", "age_weeks"])

    def test_inherited_fields_are_narrowed(self):
        puppy = flatten_model(_MODELS / "Puppy.yaml", self.registry).data["properties"]
        self.assertEqual(puppy["id"]["type"], "UserId")
        self.assertEqual(puppy["id"]["minimum"], 1)
        self.assertEqual(puppy["name"]["minLength"], 2)    # Puppy
        self.assertEqual(puppy["name"]["maxLength"], 32)   # Dog
        self.assertEqual(puppy["name"]["pattern"], "[A-Z].*")
        self.assertEqual(puppy["legs"]["type"], "u8")      # optional<u8> → u8
        self.assertEqual(puppy["legs"]["maximum"], 4)

    def test_proto_numbers_per_derivation_level(self):
        puppy = flatten_model(_MODELS / "Puppy.yaml", self.registry).data["properties"]
        numbers = {name: p["protoNumber"] for name, p in puppy.items()}
        self.assertEqual(numbers, {"id": 1, "name": 2, "legs": 3, "nickname": 4, "born_at": 5, "home": 6,
                                   "breed": 101, "friends": 102, "age_weeks": 201})

    def test_flattened_is_a_plain_object_spec(self):
        data = flatten_model(_MODELS / "Dog.yaml", self.registry).data
        self.assertEqual(data["type"], "object")
        self.assertIn("[A-Z].*", [p.get("pattern") for p in data["properties"].values()])
        self.assertIn(101, [p.get("protoNumber") for p in data["properties"].values()])


class TestNarrowing(unittest.TestCase):
    def test_new_fields_come_last(self):
        flat = _flatten_child("extra:\n  type: bool\n")
        self.assertEqual(list(flat.data["properties"])[-1], "extra")
        self.assertEqual(flat.data["properties"]["extra"]["protoNumber"], 101)

    def test_patterns_combine(self):
        flat = _flatten_child("name:\n  pattern: \"[a-z]+\"\n")
        self.assertEqual(flat.data["properties"]["name"]["pattern"], "[a-z]+")
        twice = _flatten_child("kind:\n  pattern: \"c.*\"\n")
        self.assertEqual(twice.data["properties"]["kind"]["pattern"], "c.*")

    def test_type_may_become_a_derived_type(self):
        flat = _flatten_child("id:\n  type: PetId\n", types={"PetId.yaml": "name: PetId\ntype: u64\nminimum: 1\n"})
        self.assertEqual(flat.data["properties"]["id"]["type"], "PetId")

    def test_except_values_add_up(self):
        flat = _flatten_child("id:\n  except: [7]\n")
        self.assertEqual(flat.data["properties"]["id"]["except"], [7])
        flat = _flatten_child("id:\n  type: PetId\n  except: [7]\n",
                              types={"PetId.yaml": "name: PetId\ntype: u64\nminimum: 1\nexcept: [13]\n"})
        self.assertEqual(flat.data["properties"]["id"]["except"], [7], "the type's own except stays on the type")

    def test_enum_subset(self):
        flat = _flatten_child("kind:\n  enum: [cat, dog]\n")
        self.assertEqual(flat.data["properties"]["kind"]["enum"], ["cat", "dog"])

    def test_description_may_change(self):
        flat = _flatten_child("name:\n  description: something else\n")
        self.assertEqual(flat.data["properties"]["name"]["description"], "something else")

    def test_pinned_proto_number(self):
        flat = _flatten_child("extra:\n  type: bool\n  protoNumber: 150\nmore:\n  type: bool\n")
        self.assertEqual(flat.data["properties"]["extra"]["protoNumber"], 150)
        self.assertEqual(flat.data["properties"]["more"]["protoNumber"], 101)


class TestWithoutOwnFields(unittest.TestCase):
    """A derived model may add nothing (`CreateNoteRequest: type: NoteContent`)."""

    def test_fixture_pet_is_animal_without_extra_fields(self):
        registry = load_registry(str(_MODELS / "Pet.yaml"))
        pet = flatten_model(_MODELS / "Pet.yaml", registry)
        self.assertEqual(pet.chain, ["Pet", "Animal"])
        self.assertEqual(list(pet.data["properties"]), ["id", "name", "legs", "nickname", "born_at", "home"])

    def test_without_properties_needs_a_registry_to_be_recognised(self):
        spec = {"name": "Pet", "type": "Animal"}
        self.assertFalse(is_derived_model(spec))
        self.assertTrue(is_derived_model(spec, load_registry()))

    def test_a_spec_naming_a_type_is_not_a_model(self):
        registry = load_registry()
        self.assertFalse(is_derived_model({"name": "X-Request-Id", "type": "uuid"}, registry))
        self.assertFalse(is_derived_model({"name": "When", "type": "timestamp"}, registry))
        self.assertFalse(is_derived_model({"name": "Plain", "type": "string"}, registry))


class TestErrors(unittest.TestCase):
    def assertRejected(self, child_props, message, types=None):
        with self.assertRaisesRegex(ModelSpecError, message):
            _flatten_child(child_props, types)

    def test_widening_max_length(self):
        self.assertRejected("name:\n  maxLength: 100\n", "widens")

    def test_widening_minimum(self):
        self.assertRejected("id:\n  minimum: 0\n", "widens")

    def test_required_cannot_become_optional(self):
        self.assertRejected("name:\n  type: optional<string>\n", "cannot become optional")

    def test_array_cannot_become_scalar(self):
        self.assertRejected("tags:\n  type: string\n", "array and non-array")

    def test_unrelated_type(self):
        self.assertRejected("id:\n  type: string\n", "not u64 or a type derived from it")

    def test_parent_type_is_not_a_derived_type(self):
        # a type that merely has the same root is not derived from u64's *field*: i64 ≠ u64
        self.assertRejected("id:\n  type: i64\n", "not u64")

    def test_nullable_cannot_be_added(self):
        self.assertRejected("nickname:\n  nullable: true\n", "cannot become nullable")

    def test_enum_cannot_grow(self):
        self.assertRejected("kind:\n  enum: [cat, cow]\n", "subset")

    def test_unknown_parent(self):
        with _Spec({"A.yaml": "name: A\ntype: Nope\nproperties:\n  x:\n    type: bool\n"}) as spec:
            with self.assertRaisesRegex(ModelSpecError, "unknown parent model 'Nope'"):
                spec.flatten("A.yaml")

    def test_parent_must_be_a_model(self):
        with _Spec({"A.yaml": "name: A\ntype: Slug\nproperties:\n  x:\n    type: bool\n"},
                   {"Slug.yaml": "name: Slug\ntype: string\n"}) as spec:
            with self.assertRaisesRegex(ModelSpecError, "is a type, not a model"):
                spec.flatten("A.yaml")

    def test_cycle(self):
        with _Spec({"A.yaml": "name: A\ntype: B\nproperties:\n  x:\n    type: bool\n",
                    "B.yaml": "name: B\ntype: A\nproperties:\n  y:\n    type: bool\n"}) as spec:
            with self.assertRaisesRegex(ModelSpecError, "cycle"):
                spec.flatten("A.yaml")


_MESSAGE = """
name: Message
type: object
properties:
  type_id:
    type: u32
    maximum: 1000
    unique: override
"""


def _flatten_message(child_props, base=_MESSAGE):
    """Flatten `Ping: type: Message` with the given properties block."""
    child = "name: Ping\ntype: Message\nproperties:\n" + textwrap.indent(textwrap.dedent(child_props), "  ")
    with _Spec({"Message.yaml": base, "Ping.yaml": child}) as spec:
        return spec.flatten("Ping.yaml")


class TestConstAndUnique(unittest.TestCase):
    """A family base declares `unique: override`; its messages fix the field with `const:`."""

    def test_const_overrides_the_family_field(self):
        flat = _flatten_message("type_id:\n  const: 7\ntext:\n  type: string\n")
        self.assertEqual(flat.data["properties"]["type_id"],
                         {"type": "u32", "maximum": 1000, "unique": "override", "const": 7, "protoNumber": 1})

    def test_an_intermediate_model_may_leave_it_open(self):
        flat = _flatten_message("text:\n  type: string\n")
        self.assertNotIn("const", flat.data["properties"]["type_id"])

    def assertRejected(self, child_props, message, base=_MESSAGE):
        with self.assertRaisesRegex(ModelSpecError, message):
            _flatten_message(child_props, base)

    def test_const_rules(self):
        self.assertRejected("type_id:\n  const: 1001\n", "outside the field's range")
        self.assertRejected("type_id:\n  const: \"1\"\n", "must be an integer")
        self.assertRejected("type_id:\n  const: true\n", "must be an integer")
        self.assertRejected("type_id:\n  unique: override\n", "belongs where the field is declared")
        self.assertRejected("tags:\n  type: array<string>\n  const: 1\n", "needs a required integer")

    def test_unique_rules(self):
        base = lambda extra: _MESSAGE.replace("    unique: override\n", extra)  # noqa: E731
        self.assertRejected("x:\n  type: bool\n", "can only be `override`", base("    unique: true\n"))
        self.assertRejected("x:\n  type: bool\n", "it is left open here",
                            base("    unique: override\n    const: 1\n"))
        self.assertRejected("x:\n  type: bool\n", "needs a required integer",
                            _MESSAGE.replace("type: u32", "type: optional<u32>"))
        self.assertRejected("x:\n  type: bool\n", "needs a required integer",
                            _MESSAGE.replace("type: u32", "type: f64"))

    def test_a_string_family(self):
        base = ("name: Message\ntype: object\nproperties:\n  command:\n    type: string\n"
                "    pattern: \"^[a-z0-9_]{1,32}$\"\n    unique: override\n")
        flat = _flatten_message("command:\n  const: echo\n", base)
        self.assertEqual(flat.data["properties"]["command"]["const"], "echo")
        self.assertRejected("command:\n  const: Echo!\n", "does not match the field's pattern", base)
        self.assertRejected("command:\n  const: 7\n", "must be a string", base)
        self.assertRejected("command:\n  const: ''\n", "outside the field's length",
                            base.replace("    unique", "    minLength: 1\n    unique"))

    def test_a_child_cannot_change_an_inherited_const(self):
        child = "name: Ping\ntype: Message\nproperties:\n  type_id:\n    const: 1\n"
        grandchild = "name: Pong\ntype: Ping\nproperties:\n  type_id:\n    const: 2\n"
        with _Spec({"Message.yaml": _MESSAGE, "Ping.yaml": child, "Pong.yaml": grandchild}) as spec:
            with self.assertRaisesRegex(ModelSpecError, "already const 1"):
                spec.flatten("Pong.yaml")


class TestShortForm(unittest.TestCase):
    """`name: Type` is `name: {type: Type}`; generators only ever see the long form."""

    _LONG = "name: Pet\ntype: object\nproperties:\n  id:\n    type: u64\n  tags:\n    type: array<string>\n  nick:\n    type: optional<string>\n"
    _SHORT = "name: Pet\ntype: object\nproperties:\n  id: u64 # a comment is not a description\n  tags: array<string>\n  nick: optional<string>\n"

    def test_short_and_long_forms_flatten_the_same(self):
        with _Spec({"Long.yaml": self._LONG, "Short.yaml": self._SHORT}) as spec:
            self.assertEqual(spec.flatten("Long.yaml").data["properties"], spec.flatten("Short.yaml").data["properties"])

    def test_load_spec_returns_the_long_form(self):
        with _Spec({"Short.yaml": self._SHORT}) as spec:
            props = load_spec(spec.root / "models" / "Short.yaml")["properties"]
        self.assertEqual(props["id"], {"type": "u64"})
        self.assertEqual(props["tags"], {"type": "array<string>"})

    def test_forms_mix_in_one_model(self):
        flat = _flatten_child("owner: string\nextra:\n  type: bool\n  protoNumber: 150\n")
        self.assertEqual(flat.data["properties"]["owner"]["type"], "string")
        self.assertEqual(flat.data["properties"]["extra"]["protoNumber"], 150)

    def test_an_inherited_field_narrowed_to_a_derived_type(self):
        flat = _flatten_child("id: PetId\n", types={"PetId.yaml": "name: PetId\ntype: u64\nminimum: 1\n"})
        self.assertEqual(flat.data["properties"]["id"]["type"], "PetId")
        self.assertEqual(flat.data["properties"]["id"]["minimum"], 1, "the parent's constraints are kept")

    def test_the_short_form_narrows_like_the_long_one(self):
        with self.assertRaises(ModelSpecError):
            _flatten_child("legs: string\n")

    def test_an_empty_field_takes_the_inherited_one_as_it_is(self):
        flat = _flatten_child("name:\n")
        self.assertEqual(flat.data["properties"]["name"]["maxLength"], 64)

    def test_anything_else_is_an_error(self):
        for bad in ("id: [u64]\n", "id: 7\n", "id: ''\n"):
            with self.subTest(bad=bad):
                spec_text = "name: Pet\ntype: object\nproperties:\n  " + bad
                with _Spec({"Pet.yaml": spec_text}) as spec:
                    with self.assertRaisesRegex(ModelSpecError, "field 'id'"):
                        spec.flatten("Pet.yaml")


class TestNesting(unittest.TestCase):
    """A model holds the models it nests by value: it can't contain itself, directly or through others."""

    def test_a_model_nesting_itself_is_an_error(self):
        for field in ("next: Node\n", "next: optional<Node>\n", "next:\n    type: Node\n    nullable: true\n"):
            with self.subTest(field=field):
                node = "name: Node\ntype: object\nproperties:\n  id: u64\n  " + field
                with _Spec({"Node.yaml": node}) as spec:
                    with self.assertRaisesRegex(ModelSpecError, r"model 'Node' nests itself by value: Node\.next \(Node\)"):
                        spec.check_nesting("Node.yaml")

    def test_a_cycle_through_other_models_is_an_error(self):
        models = {
            "A.yaml": "name: A\ntype: object\nproperties:\n  b: B\n",
            "B.yaml": "name: B\ntype: object\nproperties:\n  c: optional<C>\n",
            "C.yaml": "name: C\ntype: object\nproperties:\n  a: optional<A>\n",
        }
        with _Spec(models) as spec:
            for name, path in (("A", "A.b (B) → B.c (C) → C.a (A)"), ("B", "B.c (C) → C.a (A) → A.b (B)")):
                with self.subTest(model=name):
                    with self.assertRaisesRegex(ModelSpecError, f"model '{name}' nests itself by value: {re.escape(path)}"):
                        spec.check_nesting(f"{name}.yaml")

    def test_an_inherited_field_counts(self):
        models = {
            "Base.yaml": "name: Base\ntype: object\nproperties:\n  child: optional<Child>\n",
            "Child.yaml": "name: Child\ntype: Base\nproperties:\n  extra: string\n",
        }
        with _Spec(models) as spec:
            with self.assertRaisesRegex(ModelSpecError, r"model 'Child' nests itself by value: Child\.child \(Child\)"):
                spec.check_nesting("Child.yaml")

    def test_arrays_enums_types_and_shared_models_are_fine(self):
        models = {
            "Tree.yaml": "name: Tree\ntype: object\nproperties:\n  children: array<Tree>\n  leaf: optional<Leaf>\n"
                         "  other: Leaf\n  id: NodeId\n",
            "Leaf.yaml": "name: Leaf\ntype: object\nproperties:\n  text: string\n",
        }
        with _Spec(models, types={"NodeId.yaml": "name: NodeId\ntype: u64\n"}) as spec:
            spec.check_nesting("Tree.yaml")  # no error: an array may be empty, Leaf twice is no cycle


if __name__ == "__main__":
    unittest.main()
