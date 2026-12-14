// boxpp/service/ResourceNames.hpp — the check of a service's declared resources (spec
// `resources:`) against its settings.

#include <string>
#include <vector>

#include <boxpp/service/ResourceNames.hpp>
#include <gtest/gtest.h>

namespace
{

bool contains(const std::vector<std::string>& errors, const std::string& text)
{
  for (const auto& e : errors)
  {
    if (e.find(text) != std::string::npos)
    {
      return true;
    }
  }
  return false;
}

} // namespace

TEST(ResourceNamesTest, MatchingNamesInAnyOrderAreFine)
{
  EXPECT_TRUE(boxpp::checkResourceNames("redis", {"cache", "sessions"}, {"sessions", "cache"}).empty());
  EXPECT_TRUE(boxpp::checkResourceNames("redis", {}, {}).empty());
}

TEST(ResourceNamesTest, DeclaredButNotConfigured)
{
  const auto errors = boxpp::checkResourceNames("redis", {"cache", "sessions"}, {"cache"});
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "declares redis 'sessions'")) << ::testing::PrintToString(errors);
}

TEST(ResourceNamesTest, ConfiguredButNotDeclared)
{
  // A misspelled name is both: the declared one is missing, the configured one unknown.
  const auto errors = boxpp::checkResourceNames("postgres", {"orders"}, {"oders"});
  ASSERT_EQ(errors.size(), 2u);
  EXPECT_TRUE(contains(errors, "entry 'oders' that the service spec does not declare (resources.postgres: orders)"));
  EXPECT_TRUE(contains(errors, "declares postgres 'orders'"));
}

TEST(ResourceNamesTest, KindNotDeclaredAtAll)
{
  const auto errors = boxpp::checkResourceNames("tgbot", {}, {"main"});
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "(resources.tgbot: none)")) << ::testing::PrintToString(errors);
}

TEST(ResourceNamesTest, DuplicateEntry)
{
  const auto errors = boxpp::checkResourceNames("http", {"public"}, {"public", "public"});
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "two entries named 'public'")) << ::testing::PrintToString(errors);
}
