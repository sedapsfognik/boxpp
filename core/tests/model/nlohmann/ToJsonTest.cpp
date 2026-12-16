// Every generated model's toJson(): its validator's write through the JSON adapter the build
// compiles, as compact text. nlohmann orders the keys by name.

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"

#include <optional>
#include <string>

#include <gtest/gtest.h>

namespace
{

TEST(ToJsonTest, IsWhatTheValidatorWritesWithKeysByName)
{
  const AddressValidator::CreateResult created = AddressValidator::create(std::string("1 Main St"), std::string("Springfield"), std::string("12345"));
  ASSERT_TRUE(created.model) << created.error.value_or("");
  EXPECT_EQ(created.model->toJson(), R"({"city":"Springfield","street":"1 Main St","zipcode":"12345"})");
}

TEST(ToJsonTest, InvalidUtf8IsReplacedNotThrown)
{
  const AddressValidator::CreateResult created = AddressValidator::create(std::nullopt, std::string("Spring\xff"), std::nullopt);
  ASSERT_TRUE(created.model) << created.error.value_or("");
  EXPECT_EQ(created.model->toJson(), "{\"city\":\"Spring\xef\xbf\xbd\"}");
}

} // namespace
