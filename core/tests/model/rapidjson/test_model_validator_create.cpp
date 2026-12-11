// Tests for the static Validator::create<Reader> API - RapidJSON version

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/UserProfile.hpp"
#include "models/UserProfileValidator.hpp"
#include "utils/rapidjson_access.hpp"

#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#include <boxpp/adapters/pistache/url_params_reader.hpp>
#include <gtest/gtest.h>
#include <rapidjson/document.h>

namespace
{

TEST(ModelValidatorCreateTest, CreateFromJsonStringSucceeds)
{
  const std::string json = R"({
    "street": "123 Main St",
    "city": "Springfield",
    "zipcode": "12345"
  })";

  const auto [address, error] = AddressValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_FALSE(error.has_value());
  ASSERT_NE(address, nullptr);
  EXPECT_EQ(address->city(), "Springfield");
  EXPECT_EQ(address->street().value_or(""), "123 Main St");
  EXPECT_EQ(address->zipcode().value_or(""), "12345");
}

TEST(ModelValidatorCreateTest, CreateFromJsonStringWithValidationErrorFails)
{
  const std::string json = R"({
    "street": "A",
    "zipcode": "bad"
  })";

  const auto [address, error] = AddressValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(address, nullptr);
  // Error should mention the validation failures
  EXPECT_NE(error->find("street"), std::string::npos);
  EXPECT_NE(error->find("city"), std::string::npos);
}

TEST(ModelValidatorCreateTest, CreateFromJsonStringWithInvalidJsonFails)
{
  const std::string invalidJson = "{ not valid json }";

  const auto [address, error] = AddressValidator::create<boxpp::RapidJsonReader>(invalidJson);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(address, nullptr);
}

TEST(ModelValidatorCreateTest, CreateFromUrlParamsSucceeds)
{
  const std::string params = "street=123%20Main%20St&city=Springfield&zipcode=12345";

  const auto [address, error] = AddressValidator::create<boxpp::UrlParamsReader>(params);

  EXPECT_FALSE(error.has_value());
  ASSERT_NE(address, nullptr);
  EXPECT_EQ(address->city(), "Springfield");
}

TEST(ModelValidatorCreateTest, CreateComplexModelFromJsonSucceeds)
{
  const std::string json = R"({
    "userId": 42,
    "username": "alice",
    "email": "alice@example.com",
    "age": 25,
    "score": 100,
    "isActive": true,
    "status": "active",
    "address": {
      "street": "123 Main St",
      "city": "Springfield",
      "zipcode": "12345"
    }
  })";

  const auto [user, error] = UserProfileValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_FALSE(error.has_value()) << "Error: " << error.value_or("");
  ASSERT_NE(user, nullptr);
  EXPECT_EQ(user->userId(), 42);
  EXPECT_EQ(user->username(), "alice");
  EXPECT_EQ(user->email(), "alice@example.com");
  EXPECT_TRUE(user->isActive());
}

TEST(ModelValidatorCreateTest, CreateWithMissingRequiredFieldsFails)
{
  const std::string json = R"({
    "username": "alice"
  })";

  const auto [user, error] = UserProfileValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(user, nullptr);
  // Should mention missing required fields
  EXPECT_NE(error->find("userId"), std::string::npos);
}

// ============================================================================
// Write API Tests
// ============================================================================

TEST(ModelValidatorWriteTest, WriteToJsonSucceeds)
{
  // First create a valid address
  const auto [address, createError] = AddressValidator::create("123 Main St", "Springfield", "12345");
  ASSERT_FALSE(createError.has_value());
  ASSERT_NE(address, nullptr);

  // Write to JSON using MIME type string
  const auto result = AddressValidator::write<rapidjson::Document>(*address, "application/json");

  EXPECT_FALSE(result.error.has_value());
  ASSERT_TRUE(result.data.has_value());
  const auto& json = *result.data;
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "city")), "Springfield");
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "street")), "123 Main St");
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "zipcode")), "12345");
}

TEST(ModelValidatorWriteTest, RoundTripJsonSucceeds)
{
  const std::string inputJson = R"({
    "street": "456 Elm St",
    "city": "Metropolis",
    "zipcode": "67890"
  })";

  // Create from JSON
  const auto [address, createError] = AddressValidator::create<boxpp::RapidJsonReader>(inputJson);
  ASSERT_FALSE(createError.has_value());
  ASSERT_NE(address, nullptr);

  // Write back to JSON
  const auto result = AddressValidator::write<rapidjson::Document>(*address, "application/json");
  ASSERT_FALSE(result.error.has_value());
  ASSERT_TRUE(result.data.has_value());
  const auto& json = *result.data;

  // Verify round-trip
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "city")), "Metropolis");
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "street")), "456 Elm St");
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&json, "zipcode")), "67890");
}

} // namespace
