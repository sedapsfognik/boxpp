"""tools/boxpp-layout: its rules, and the repository's hand-written C++ passing them
(.claude/rules/cpp-code.md, "Files: one thing each, the interface apart from the code")."""

import importlib.util
import subprocess
import sys
import unittest
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def load_checker():
    loader = SourceFileLoader("boxpp_layout", str(ROOT / "tools" / "boxpp-layout"))
    spec = importlib.util.spec_from_loader("boxpp_layout", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


CHECKER = load_checker()


class TestRules(unittest.TestCase):
    def assertFlags(self, name: str, code: str, fragment: str):
        found = CHECKER.check_text(name, code)
        self.assertTrue(any(fragment in p for p in found), f"{name} should be flagged for {fragment!r}: {found}")

    def assertClean(self, name: str, code: str):
        self.assertEqual(CHECKER.check_text(name, code), [], code)

    def test_a_header_has_no_body(self):
        self.assertFlags("Foo.hpp", "class Foo\n{\n  int x() const noexcept\n  {\n    return 1;\n  }\n};\n", "function body")
        self.assertFlags("Foo.hpp", "class Foo\n{\n  Foo(int a) : a_(a)\n  {\n  }\n  int a_;\n};\n", "function body")
        self.assertFlags("Sum.hpp", "inline int sum(int a, int b) noexcept\n{\n  return a + b;\n}\n", "function body")

    def test_default_stays_on_the_declaration(self):
        self.assertClean("Foo.hpp", "class Foo\n{\npublic:\n  virtual ~Foo() noexcept = default;\n};\n")
        self.assertFlags("Foo.cpp", "#include \"Foo.hpp\"\n\nnamespace a\n{\n\nFoo::~Foo() noexcept = default;\n\n} // namespace a\n", "only `= default`")
        self.assertClean("Foo.cpp", "struct Foo::Impl\n{\n};\nFoo::~Foo() noexcept = default;\nint Foo::f() const noexcept\n{\n  return 1;\n}\n")

    def test_declarations_and_data_are_fine(self):
        self.assertClean(
            "Foo.hpp",
            "#pragma once\nnamespace a\n{\nclass Foo : public Base<int>\n{\npublic:\n  virtual ~Foo() noexcept;\n"
            "  Foo(const Foo&) = delete;\n  virtual int f() const noexcept = 0;\nprivate:\n  std::map<int, int> m_{};\n"
            "  std::vector<int> v_{1, 2};\n  bool on_ = false;\n};\n} // namespace a\n",
        )

    def test_one_thing_per_file(self):
        self.assertFlags("Bar.hpp", "struct Bar\n{\n  int x = 0;\n};\nstruct Baz\n{\n};\n", "more than one type")
        self.assertFlags("Mix.hpp", "struct Mix\n{\n  int x;\n};\nint helper() noexcept;\n", "free functions beside")
        self.assertClean("Words.hpp", "std::string cut(const std::string& words) noexcept;\nstd::string trim(const std::string& words) noexcept;\n")

    def test_a_template_and_its_specialisations_are_one_thing(self):
        self.assertClean(
            "Result.hpp",
            "template<typename T>\nstruct Result\n{\n  bool ok() const noexcept;\n};\ntemplate<>\nstruct Result<void>\n{\n  bool ok() const noexcept;\n};\n"
            "template<>\nbool Result<int>::ok() const noexcept;\n",
        )

    def test_the_file_is_named_after_its_type(self):
        self.assertFlags("Other.hpp", "class Catalog\n{\n};\n", "name it Catalog.hpp")
        self.assertClean("Ack.hpp", "template<>\nclass Result<void>\n{\n};\nusing Ack = Result<void>;\n")

    def test_an_alias_has_no_file_of_its_own(self):
        self.assertFlags("Status.hpp", "#pragma once\nnamespace a\n{\nusing Status = std::optional<ServiceError>;\n} // namespace a\n", "only an alias")
        self.assertFlags("Read.hpp", "template<class T>\nusing Read = Result<T>;\n", "only an alias")
        self.assertClean("ServiceErrors.hpp", "using Status = std::optional<ServiceError>;\nFailure failure(const std::string& words) noexcept;\n")
        self.assertClean("Types.hpp", "namespace a\n{\nusing api::Currency;\nusing api::MoneyType;\n} // namespace a\n")

    def test_names_and_extensions(self):
        self.assertFlags("errors.h", "int f();\n", ".h file")
        self.assertFlags("model_validator.hpp", "int f();\n", "not PascalCase")
        self.assertClean("main.cpp", "int main()\n{\n  return 0;\n}\n")
        self.assertFlags("IDataReader.hpp", "class IDataReader\n{\n};\n", "I prefix")
        self.assertClean("Id.hpp", "class Id\n{\n};\n")
        self.assertClean("IntegerFieldValidator.hpp", "class IntegerFieldValidator\n{\n};\n")

    def test_a_source_defines_no_type_of_its_own(self):
        self.assertFlags("Foo.cpp", "namespace\n{\nstruct Helper\n{\n};\n}\n", "struct Helper defined in a .cpp")
        self.assertClean("Foo.cpp", "struct Foo::Impl\n{\n};\nint Foo::f() const noexcept\n{\n  return 1;\n}\n")

    def test_public_comes_first(self):
        self.assertFlags("Foo.hpp", "class Foo\n{\n  int a_;\n\npublic:\n  Foo() noexcept;\n};\n", "out of order")
        self.assertFlags("Foo.hpp", "class Foo\n{\nprivate:\n  int a_;\npublic:\n  Foo() noexcept;\n};\n", "out of order")
        self.assertFlags("Foo.hpp", "struct Foo\n{\nprotected:\n  int a_;\npublic:\n  int b_;\n};\n", "out of order")
        self.assertFlags("Foo.hpp", "class Foo\n{\n  friend class Bar;\npublic:\n  Foo() noexcept;\n};\n", "out of order")
        self.assertFlags("FooTest.cpp", "TEST(A, B)\n{\n  class Local\n  {\n    int a_;\n  public:\n    int f();\n  };\n}\n", "out of order")
        self.assertClean(
            "Foo.hpp",
            "class Foo : public Base, private Other\n{\npublic:\n  class Key\n  {\n    friend class Bar;\n    Key() noexcept;\n  };\n  Foo() noexcept;\n"
            "\nprotected:\n  int p_ = 0;\n\nprivate:\n  int a_ = 0;\n};\n",
        )
        self.assertClean("Foo.hpp", "enum class Foo : int\n{\n  A,\n};\n")
        self.assertClean("Foo.hpp", "struct Foo\n{\n  int a = 0;\n\nprivate:\n  int b_ = 0;\n};\n")

    def test_types_then_constructors_then_functions_then_data(self):
        self.assertFlags("Spec.hpp", "struct Spec\n{\n  int planner = 0;\n\n  Spec(int planner) noexcept;\n};\n", "a constructor")
        self.assertFlags("Spec.hpp", "class Spec\n{\npublic:\n  bool ok() const noexcept;\n  Spec() noexcept;\n};\n", "a constructor")
        self.assertFlags("Spec.hpp", "class Spec\n{\npublic:\n  virtual ~Spec() noexcept = default;\n  using Ptr = int;\n};\n", "a type or alias")
        self.assertFlags("Spec.hpp", "struct Spec\n{\n  int error = 0;\n  bool ok() const noexcept;\n};\n", "a function")
        self.assertClean(
            "Spec.hpp",
            "class Spec\n{\npublic:\n  using Ptr = int;\n  struct Fields\n  {\n    int a = 0;\n  };\n\n  Spec() noexcept;\n"
            "  Spec& operator=(const Spec& other) noexcept;\n  ~Spec() noexcept;\n\n  bool ok() const noexcept;\n"
            "  static constexpr int kSize = 3;\n\nprivate:\n  friend class Other;\n  explicit Spec(int value) noexcept;\n"
            "  void helper() noexcept;\n  struct event_base* base_;\n  std::function<void(int)> callback_;\n};\n",
        )

    def test_macro_headers_may_hold_bodies(self):
        self.assertClean("HttpRouteMacros.hpp", "#define BOXPP_X(a) \\\n  void a()\n")

    def test_comments_and_strings_are_ignored(self):
        self.assertClean("Foo.hpp", '// int f() { return 1; }\nconst char* text() noexcept; /* struct A {}; */\n')


class TestRepository(unittest.TestCase):
    def test_hand_written_cpp_follows_the_rules(self):
        result = subprocess.run([sys.executable, str(ROOT / "tools" / "boxpp-layout")], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
