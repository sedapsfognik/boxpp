"""tools/boxpp_blank_lines.py: one empty line after every control block, bare scope and multi-line braced
statement that a statement follows, and around every multi-line declaration or assignment
(.claude/rules/cpp-code.md, "Formatting is clang-format's")."""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools"))

import boxpp_blank_lines  # noqa: E402


def lines(*rows: str) -> str:
    return "\n".join(rows) + "\n"


class TestBlankLines(unittest.TestCase):
    def assertFixed(self, before: str, after: str):
        self.assertEqual(boxpp_blank_lines.fix_text(before), after)
        self.assertEqual(boxpp_blank_lines.fix_text(after), after, "fixing twice changes nothing")

    def assertKept(self, code: str):
        self.assertFixed(code, code)

    def test_if_followed_by_a_statement(self):
        self.assertFixed(
            lines("  if (!json)", "  {", "    return EXIT_FAILURE;", "  }", "  const auto settings = read(json);"),
            lines("  if (!json)", "  {", "    return EXIT_FAILURE;", "  }", "", "  const auto settings = read(json);"),
        )

    def test_if_else_if_else_chain(self):
        self.assertFixed(
            lines(
                "  if (a)",
                "  {",
                "    x = 1;",
                "  }",
                "  else if (b)",
                "  {",
                "    x = 2;",
                "  }",
                "  else",
                "  {",
                "    x = 3;",
                "  }",
                "  use(x);",
            ),
            lines(
                "  if (a)",
                "  {",
                "    x = 1;",
                "  }",
                "  else if (b)",
                "  {",
                "    x = 2;",
                "  }",
                "  else",
                "  {",
                "    x = 3;",
                "  }",
                "",
                "  use(x);",
            ),
        )

    def test_nested_blocks(self):
        self.assertFixed(
            lines(
                "  for (const Item& item : items)",
                "  {",
                "    if (item.empty())",
                "    {",
                "      continue;",
                "    }",
                "    use(item);",
                "  }",
                "  done();",
            ),
            lines(
                "  for (const Item& item : items)",
                "  {",
                "    if (item.empty())",
                "    {",
                "      continue;",
                "    }",
                "",
                "    use(item);",
                "  }",
                "",
                "  done();",
            ),
        )

    def test_loops(self):
        self.assertFixed(
            lines("  while (more())", "  {", "    next();", "  }", "  for (;;)", "  {", "    break;", "  }", "  return 0;"),
            lines("  while (more())", "  {", "    next();", "  }", "", "  for (;;)", "  {", "    break;", "  }", "", "  return 0;"),
        )

    def test_switch_with_cases(self):
        self.assertFixed(
            lines(
                "  switch (kind)",
                "  {",
                "    case Kind::A:",
                "      if (x)",
                "      {",
                "        return 1;",
                "      }",
                "    case Kind::B:",
                "    {",
                "      return 2;",
                "    }",
                "    default:",
                "      if (y)",
                "      {",
                "        return 3;",
                "      }",
                "      return 4;",
                "  }",
                "  return 0;",
            ),
            lines(
                "  switch (kind)",
                "  {",
                "    case Kind::A:",
                "      if (x)",
                "      {",
                "        return 1;",
                "      }",
                "    case Kind::B:",
                "    {",
                "      return 2;",
                "    }",
                "    default:",
                "      if (y)",
                "      {",
                "        return 3;",
                "      }",
                "",
                "      return 4;",
                "  }",
                "",
                "  return 0;",
            ),
        )

    def test_do_while(self):
        self.assertFixed(
            lines("  do", "  {", "    step();", "  } while (more());", "  finish();"),
            lines("  do", "  {", "    step();", "  } while (more());", "", "  finish();"),
        )
        self.assertKept(lines("  do", "  {", "    step();", "  }", "  while (more());"))

    def test_try_catch(self):
        self.assertFixed(
            lines(
                "  try // nothrow: library",
                "  {",
                "    call();",
                "  }",
                "  catch (const std::exception& error)",
                "  {",
                "    return error.what();",
                "  }",
                "  return {};",
            ),
            lines(
                "  try // nothrow: library",
                "  {",
                "    call();",
                "  }",
                "  catch (const std::exception& error)",
                "  {",
                "    return error.what();",
                "  }",
                "",
                "  return {};",
            ),
        )

    def test_a_lambda_body_is_not_a_control_block_but_ends_a_braced_statement(self):
        self.assertFixed(
            lines(
                "  const auto f = [&](std::int32_t x)",
                "  {",
                "    return x;",
                "  };",
                "  run([&]",
                "      {",
                "        work();",
                "      });",
                "  Handlers handlers{",
                "    [&]",
                "    {",
                "      work();",
                "    }",
                "  };",
            ),
            lines(
                "  const auto f = [&](std::int32_t x)",
                "  {",
                "    return x;",
                "  };",
                "",
                "  run([&]",
                "      {",
                "        work();",
                "      });",
                "",
                "  Handlers handlers{",
                "    [&]",
                "    {",
                "      work();",
                "    }",
                "  };",
            ),
        )

    def test_a_lambda_inside_a_condition(self):
        self.assertFixed(
            lines(
                "  if (std::ranges::any_of(items,",
                "                          [](const Item& item)",
                "                          {",
                "                            return item.empty();",
                "                          }))",
                "  {",
                "    return 1;",
                "  }",
                "  return 0;",
            ),
            lines(
                "  if (std::ranges::any_of(items,",
                "                          [](const Item& item)",
                "                          {",
                "                            return item.empty();",
                "                          }))",
                "  {",
                "    return 1;",
                "  }",
                "",
                "  return 0;",
            ),
        )

    def test_a_braced_initialiser_then_a_statement(self):
        self.assertFixed(
            lines(
                "  const Unit unit{",
                "    .moneyType = MoneyType::RealMoney,",
                "    .currency  = Currency::EUR,",
                "  };",
                "  const std::vector<std::int32_t> values",
                "  {",
                "    1, 2",
                "  }",
                "  use(unit);",
            ),
            lines(
                "  const Unit unit{",
                "    .moneyType = MoneyType::RealMoney,",
                "    .currency  = Currency::EUR,",
                "  };",
                "",
                "  const std::vector<std::int32_t> values",
                "  {",
                "    1, 2",
                "  }",
                "  use(unit);",
            ),
        )

    def test_a_call_taking_a_braced_list_then_a_statement(self):
        self.assertFixed(
            lines("  const CreateResult<Call> call = CallValidator::create({", "    .id = id,", "    .name = name,", "  });", "  if (!call.model)"),
            lines("  const CreateResult<Call> call = CallValidator::create({", "    .id = id,", "    .name = name,", "  });", "", "  if (!call.model)"),
        )

    def test_a_call_taking_a_lambda_then_a_statement(self):
        self.assertFixed(
            lines(
                "  std::sort(calls.begin(),",
                "            calls.end(),",
                "            [](const Call& left, const Call& right)",
                "            {",
                "              return left.id() < right.id();",
                "            });",
                "  return calls;",
            ),
            lines(
                "  std::sort(calls.begin(),",
                "            calls.end(),",
                "            [](const Call& left, const Call& right)",
                "            {",
                "              return left.id() < right.id();",
                "            });",
                "",
                "  return calls;",
            ),
        )

    def test_a_lambda_assigned_then_a_statement(self):
        self.assertFixed(
            lines("  const auto lend = [&]()", "  {", "    return pool.acquire();", "  };", "  run(lend);"),
            lines("  const auto lend = [&]()", "  {", "    return pool.acquire();", "  };", "", "  run(lend);"),
        )

    def test_a_braced_statement_ending_a_block_or_before_a_label(self):
        self.assertKept(lines("  {", "    use({", "      1,", "    });", "  }", "  case 2:", "    f({", "      2,", "    });", "  default:"))

    def test_a_multi_line_initialisation_stands_apart(self):
        # So clang-format never aligns its `=` with the single-line ones around it.
        self.assertFixed(
            lines(
                "  const std::int64_t amount = 1;",
                "  const Funds funds = expectValid(FundsValidator::create({",
                "                                   .amount = amount,",
                "                                 }),",
                "                                 \"Funds\");",
                "  const std::string text = funds.toJson();",
            ),
            lines(
                "  const std::int64_t amount = 1;",
                "",
                "  const Funds funds = expectValid(FundsValidator::create({",
                "                                   .amount = amount,",
                "                                 }),",
                "                                 \"Funds\");",
                "",
                "  const std::string text = funds.toJson();",
            ),
        )

    def test_a_multi_line_assignment_with_its_comment(self):
        self.assertFixed(
            lines("  use(a);", "  // the total", "  total = first +", "          second;", "  use(total);"),
            lines("  use(a);", "", "  // the total", "  total = first +", "          second;", "", "  use(total);"),
        )

    def test_a_multi_line_initialisation_first_or_last_in_its_block(self):
        self.assertKept(lines("  {", "    const Funds funds = make(1,", "                             2);", "  }"))
        self.assertFixed(
            lines("  case 1:", "    value = make(1,", "                 2);", "    break;"),
            lines("  case 1:", "    value = make(1,", "                 2);", "", "    break;"),
        )

    def test_single_line_assignments_and_other_statements_are_not_apart(self):
        self.assertKept(
            lines(
                "  const std::int64_t a = 1;",
                "  const std::int64_t b = 2;",
                "  if (a == b)",
                "  {",
                "    use(a,",
                "        b);",
                "  }",
                "",
                "  return make(a,",
                "              b);",
            )
        )
        self.assertKept(lines("  const Funds funds{", "    .amount = 1,", "    .fee    = 2,", "  };"))

    def test_type_definitions_are_not_braced_statements(self):
        self.assertKept(
            lines(
                "struct Local",
                "{",
                "  std::int32_t x;",
                "};",
                "enum class Kind",
                "{",
                "  A,",
                "};",
                "template <typename T>",
                "class Box",
                "{",
                "  T value_;",
                "};",
                "union Raw",
                "{",
                "  std::int32_t number;",
                "};",
                "std::int32_t x = 0;",
            )
        )

    def test_a_bare_scope_then_a_statement(self):
        self.assertFixed(
            lines("  const double rate = read();", "  {", "    const std::lock_guard<std::mutex> lock(mutex_);", "    cache_ = rate;", "  }", "  return rate;"),
            lines("  const double rate = read();", "  {", "    const std::lock_guard<std::mutex> lock(mutex_);", "    cache_ = rate;", "  }", "", "  return rate;"),
        )
        self.assertFixed(
            lines("  if (a)", "  {", "    x = 1;", "  }", "", "  {", "    scoped();", "  }", "  done();"),
            lines("  if (a)", "  {", "    x = 1;", "  }", "", "  {", "    scoped();", "  }", "", "  done();"),
        )

    def test_a_bare_scope_at_the_start_of_a_function(self):
        self.assertFixed(
            lines("Handle take() noexcept", "{", "  {", "    const std::lock_guard<std::mutex> lock(mutex_);", "    reuse();", "  }", "  return make();", "}"),
            lines("Handle take() noexcept", "{", "  {", "    const std::lock_guard<std::mutex> lock(mutex_);", "    reuse();", "  }", "", "  return make();", "}"),
        )

    def test_a_bare_scope_in_a_case_block(self):
        self.assertFixed(
            lines(
                "  switch (kind)",
                "  {",
                "    case Kind::A:",
                "    {",
                "      {",
                "        scoped();",
                "      }",
                "      break;",
                "    }",
                "    case Kind::B:",
                "      {",
                "        scoped();",
                "      }",
                "      break;",
                "  }",
            ),
            lines(
                "  switch (kind)",
                "  {",
                "    case Kind::A:",
                "    {",
                "      {",
                "        scoped();",
                "      }",
                "",
                "      break;",
                "    }",
                "    case Kind::B:",
                "      {",
                "        scoped();",
                "      }",
                "",
                "      break;",
                "  }",
            ),
        )

    def test_a_case_block_is_not_a_scope(self):
        self.assertKept(lines("    case Kind::A:", "    {", "      return 1;", "    }", "    default:", "    {", "      return 2;", "    }", "  }"))

    def test_a_bare_scope_right_before_the_end_of_a_block(self):
        self.assertKept(lines("void f() noexcept", "{", "  work();", "  {", "    scoped();", "  }", "}"))

    def test_functions_classes_and_namespaces_are_not_scopes(self):
        self.assertKept(
            lines(
                "namespace a",
                "{",
                "struct Local",
                "{",
                "  std::int32_t x;",
                "};",
                "class Foo final : public Bar",
                "{",
                "public:",
                "  void f() noexcept",
                "  {",
                "    work();",
                "  }",
                "  void g() noexcept;",
                "};",
                "Foo::Foo() noexcept",
                "  : a_(1)",
                "  , b_(2)",
                "{",
                "}",
                "std::int32_t x = 0;",
                "} // namespace a",
            )
        )

    def test_a_multi_line_condition(self):
        self.assertFixed(
            lines(
                "  if (found == rates.end() ||",
                "      !found->is_number())",
                "  {",
                "    return fail();",
                "  }",
                "  return rate();",
            ),
            lines(
                "  if (found == rates.end() ||",
                "      !found->is_number())",
                "  {",
                "    return fail();",
                "  }",
                "",
                "  return rate();",
            ),
        )

    def test_a_block_ending_a_function_or_a_block(self):
        self.assertKept(
            lines(
                "std::int32_t f() noexcept",
                "{",
                "  if (a)",
                "  {",
                "    if (b)",
                "    {",
                "      return 1;",
                "    }",
                "  }",
                "}",
                "",
                "void g() noexcept",
                "{",
                "}",
                "void h() noexcept;",
            )
        )
        self.assertKept("  if (a)\n  {\n    return 1;\n  }")

    def test_a_comment_after_the_block(self):
        self.assertFixed(
            lines("  if (a)", "  {", "    return 1;", "  }", "  // Then the rest.", "  rest();"),
            lines("  if (a)", "  {", "    return 1;", "  }", "", "  // Then the rest.", "  rest();"),
        )
        self.assertKept(lines("  if (a)", "  {", "    x = 1;", "  }", "  // b is never set here", "  else", "  {", "    x = 2;", "  }"))
        self.assertKept(lines("  if (a)", "  {", "    x = 1;", "  } // a is rare", "}"))

    def test_comments_and_literals_are_not_code(self):
        self.assertKept(
            lines(
                "  /* if (a)",
                "  {",
                "  }",
                "  done(); */",
                "  const char* text = R\"(",
                "  if (a)",
                "  {",
                "  }",
                "  done();",
                ")\";",
                "",
                "  const char brace = '}';",
                "  const std::int64_t big = 1'000'000;",
            )
        )
        self.assertFixed(
            lines("  if (text == \"{\")", "  {", "    return '}';", "  }", "  return 0;"),
            lines("  if (text == \"{\")", "  {", "    return '}';", "  }", "", "  return 0;"),
        )

    def test_a_macro_with_continuation_lines(self):
        self.assertKept(
            lines(
                "#define CHECK(x) \\",
                "  if (!(x))        \\",
                "  {                \\",
                "    return 1;      \\",
                "  }                \\",
                "  next()",
                "",
            )
        )

    def test_preprocessor_after_the_block(self):
        self.assertKept(lines("#ifdef A", "  if (a)", "  {", "    return 1;", "  }", "#else", "  return 2;", "#endif"))
        self.assertFixed(
            lines("  if (a)", "  {", "    return 1;", "  }", "#ifdef B", "  b();", "#endif"),
            lines("  if (a)", "  {", "    return 1;", "  }", "", "#ifdef B", "  b();", "#endif"),
        )

    def test_idempotent_on_the_repository(self):
        """Every hand-written C++ file, once fixed, stays as it is. The files are walked, not listed by
        git: the Docker build has no .git."""
        import os

        skipped = {"generated", "third_party", ".git", "build", "node_modules"}
        checked = 0
        for folder, subfolders, files in os.walk(ROOT):
            subfolders[:] = [name for name in subfolders if name not in skipped and not name.startswith("build-")]
            for name in files:
                if not name.endswith((".cpp", ".hpp", ".tpp")) or ".pb." in name:
                    continue
                path = Path(folder) / name
                once = boxpp_blank_lines.fix_text(path.read_text(encoding="utf-8"))
                self.assertEqual(boxpp_blank_lines.fix_text(once), once, str(path.relative_to(ROOT)))
                checked += 1
        self.assertGreater(checked, 100)

if __name__ == "__main__":
    unittest.main()
