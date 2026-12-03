// boxpp/service/Resources.hpp — the named-resource registry and the check of a
// service's declared resources (spec `resources:`) against its settings.

#include <boxpp/service/Resources.hpp>

#include <gtest/gtest.h>

#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

struct FakeSettings
{
  int port;
};

struct FakeClient
{
  int port;
};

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
  EXPECT_TRUE(boxpp::checkResourceNames("redis", { "cache", "sessions" }, { "sessions", "cache" }).empty());
  EXPECT_TRUE(boxpp::checkResourceNames("redis", {}, {}).empty());
}

TEST(ResourceNamesTest, DeclaredButNotConfigured)
{
  const auto errors = boxpp::checkResourceNames("redis", { "cache", "sessions" }, { "cache" });
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "declares redis 'sessions'")) << errors[0];
}

TEST(ResourceNamesTest, ConfiguredButNotDeclared)
{
  // A misspelled name is both: the declared one is missing, the configured one unknown.
  const auto errors = boxpp::checkResourceNames("postgres", { "orders" }, { "oders" });
  ASSERT_EQ(errors.size(), 2u);
  EXPECT_TRUE(contains(errors, "entry 'oders' that the service spec does not declare (resources.postgres: orders)"));
  EXPECT_TRUE(contains(errors, "declares postgres 'orders'"));
}

TEST(ResourceNamesTest, KindNotDeclaredAtAll)
{
  const auto errors = boxpp::checkResourceNames("tgbot", {}, { "main" });
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "(resources.tgbot: none)")) << errors[0];
}

TEST(ResourceNamesTest, DuplicateEntry)
{
  const auto errors = boxpp::checkResourceNames("http", { "public" }, { "public", "public" });
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_TRUE(contains(errors, "two entries named 'public'")) << errors[0];
}

TEST(NamedResourcesTest, GetByName)
{
  boxpp::NamedResources<FakeClient, FakeSettings> http("http");
  auto& pub      = http.add("public", std::make_shared<const FakeSettings>(FakeSettings{ 9080 }));
  auto& admin    = http.add("admin", std::make_shared<const FakeSettings>(FakeSettings{ 9081 }));
  pub.resource   = std::make_unique<FakeClient>(FakeClient{ 9080 });
  admin.resource = std::make_unique<FakeClient>(FakeClient{ 9081 });

  EXPECT_EQ(http.get("admin", "svc").port, 9081);
  EXPECT_EQ(http.get("public", "svc").port, 9080);
  EXPECT_EQ(http.settings("admin", "svc")->port, 9081);
  EXPECT_TRUE(http.has("public"));
  EXPECT_EQ(http.names(), (std::vector<std::string>{ "public", "admin" }));
}

TEST(NamedResourcesTest, UnknownNameThrowsWithWhatIsDeclared)
{
  boxpp::NamedResources<FakeClient, FakeSettings> redis("redis");
  redis.add("cache", std::make_shared<const FakeSettings>(FakeSettings{ 6379 })).resource =
    std::make_unique<FakeClient>(FakeClient{ 6379 });
  try
  {
    redis.get("cahce", "orders_service");
    FAIL() << "no exception";
  }
  catch (const std::logic_error& e)
  {
    EXPECT_STREQ(e.what(), "service 'orders_service' has no redis named 'cahce' (declared: cache)");
  }
  EXPECT_THROW(redis.settings("nope", "orders_service"), std::logic_error);
}

TEST(NamedResourcesTest, NotStartedYet)
{
  boxpp::NamedResources<FakeClient, FakeSettings> mysql("mysql");
  mysql.add("audit", std::make_shared<const FakeSettings>(FakeSettings{ 3306 }));
  EXPECT_FALSE(mysql.has("audit"));
  EXPECT_NE(mysql.settings("audit", "svc"), nullptr); // settings are known before start()
  EXPECT_THROW(mysql.get("audit", "svc"), std::logic_error);
}
