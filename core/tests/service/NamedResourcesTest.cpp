// boxpp/service/NamedResources.hpp — one kind's resources by name.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <boxpp/service/NamedResources.hpp>
#include <gtest/gtest.h>

namespace
{

struct FakeSettings
{
  std::int32_t port;
};

struct FakeClient
{
  std::int32_t port;
};

} // namespace

TEST(NamedResourcesTest, GetByName)
{
  boxpp::NamedResources<FakeClient, FakeSettings> http("http");
  auto& pub      = http.add("public", std::make_shared<const FakeSettings>(FakeSettings{9080}));
  auto& admin    = http.add("admin", std::make_shared<const FakeSettings>(FakeSettings{9081}));
  pub.resource   = std::make_unique<FakeClient>(FakeClient{9080});
  admin.resource = std::make_unique<FakeClient>(FakeClient{9081});

  EXPECT_EQ(http.get("admin", "svc").port, 9081);
  EXPECT_EQ(http.get("public", "svc").port, 9080);
  EXPECT_EQ(http.settings("admin", "svc")->port, 9081);
  EXPECT_TRUE(http.has("public"));
  EXPECT_EQ(http.names(), (std::vector<std::string>{"public", "admin"}));
}

TEST(NamedResourcesTest, UnknownNameIsFatalWithWhatIsDeclared)
{
  boxpp::NamedResources<FakeClient, FakeSettings> redis("redis");
  redis.add("cache", std::make_shared<const FakeSettings>(FakeSettings{6379})).resource = std::make_unique<FakeClient>(FakeClient{6379});
  EXPECT_DEATH(redis.get("cahce", "orders_service"), "boxpp fatal: service 'orders_service' has no redis named 'cahce' \\(declared: cache\\)");
  EXPECT_DEATH(redis.settings("nope", "orders_service"), "service 'orders_service' has no redis named 'nope'");
}

TEST(NamedResourcesTest, NotStartedYet)
{
  boxpp::NamedResources<FakeClient, FakeSettings> mysql("mysql");
  mysql.add("audit", std::make_shared<const FakeSettings>(FakeSettings{3306}));
  EXPECT_FALSE(mysql.has("audit"));
  EXPECT_NE(mysql.settings("audit", "svc"), nullptr); // settings are known before start()
  EXPECT_DEATH(mysql.get("audit", "svc"), "mysql 'audit' of service 'svc' is used before BaseService::start\\(\\) created it");
}
