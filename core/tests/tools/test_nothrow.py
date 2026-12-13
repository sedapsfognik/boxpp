"""tools/boxpp-nothrow: its rules, and the repository's hand-written C++ passing them
(.claude/rules/cpp-code.md, "No throw" and "No crash")."""

import importlib.util
import unittest
from importlib.machinery import SourceFileLoader
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def load_checker():
    loader = SourceFileLoader("boxpp_nothrow", str(ROOT / "tools" / "boxpp-nothrow"))
    spec = importlib.util.spec_from_loader("boxpp_nothrow", loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


CHECKER = load_checker()


def problems(code: str):
    return CHECKER.check_text("x.cpp", code)


class TestRules(unittest.TestCase):
    def assertFlags(self, code: str, fragment: str):
        found = problems(code)
        self.assertTrue(any(fragment in p for p in found), f"{code!r} should be flagged for {fragment!r}: {found}")

    def assertClean(self, code: str):
        self.assertEqual(problems(code), [], code)

    def test_throw_and_rethrow(self):
        self.assertFlags('void f() { throw std::runtime_error("x"); }', "throw")
        self.assertFlags("std::rethrow_exception(e);", "rethrow")

    def test_try_needs_a_library_boundary(self):
        self.assertFlags("try\n{\n}\ncatch (...)\n{\n}", "try without")
        self.assertClean("try // nothrow: sqlpp11\n{\n}\ncatch (const std::exception& e)\n{\n}")

    def test_throwing_standard_calls(self):
        self.assertFlags("const auto n = std::stoi(text);", "std::sto*")
        self.assertFlags("const auto& m = std::get<WsMessage>(parsed);", "std::get<Type>")
        self.assertClean("const auto& first = std::get<0>(pair);")

    def test_one_spelling_per_operator(self):
        self.assertFlags("bool f(bool a, bool b) { return a and b; }", "alternative operator token")
        self.assertFlags("bool f(bool a) { return not a; }", "alternative operator token")
        self.assertFlags("int f(int a, int b) { return a bitand b; }", "alternative operator token")
        self.assertClean("bool f(bool a, bool b) { return a && !b; }")
        self.assertClean("// a and b, or not\nint x = 0;")
        self.assertClean("const char* s = \"this and that\";")
        self.assertClean("int notFound = 0;")

    def test_at_is_allowed(self):
        # Bounds-checked: a miss throws std::out_of_range, which a noexcept function turns
        # into an immediate stop. Defined, never undefined behaviour.
        self.assertClean("const auto& e = v.at(3);")
        self.assertClean("const auto& value = config.at(key);")

    def test_unchecked_access(self):
        self.assertFlags("x = v[i];", "subscript")
        self.assertFlags('j["key"] = 1;', "subscript")
        self.assertFlags("char buf[37];", "subscript")
        self.assertFlags("v.front();", "front()/back()")
        self.assertFlags("s.substr(1);", "substr")
        self.assertClean("const auto [a, b] = pair;")
        self.assertClean("[[nodiscard]] bool f();")
        self.assertClean("auto f = [&](int) { return 1; };")

    def test_casts_raw_memory_and_c_functions(self):
        self.assertFlags("reinterpret_cast<char*>(p);", "reinterpret_cast")
        self.assertFlags("auto* p = new Foo();", "new/delete")
        self.assertFlags("std::memcpy(a, b, n);", "C string")
        self.assertFlags("assert(x);", "abort/exit/assert")
        self.assertClean("Foo(const Foo&) = delete;")
        self.assertClean("std::snprintf(buf.data(), buf.size(), \"%d\", n);")

    def test_comments_and_strings_are_ignored(self):
        self.assertClean('// throw v[i]\nconst char* s = "throw x[0] .at(1)";')
        self.assertClean("/* reinterpret_cast<T*>(p) */")
        self.assertClean('const auto raw = R"(throw [0])";')

    def test_safe_marker(self):
        self.assertClean("target[name] = value; // safe: an object, checked above")
        self.assertClean("reinterpret_cast<T*>(self)->handler(); /* safe: the route helper */ \\")
        self.assertFlags("throw x; // safe: no", "throw")  # no-throw has no opt-out


class TestRepository(unittest.TestCase):
    def test_hand_written_cpp_passes(self):
        found = CHECKER.check_paths([ROOT / d for d in CHECKER.DEFAULT_DIRS])
        self.assertEqual(found, [], "\n".join(found[:40]))


if __name__ == "__main__":
    unittest.main()
