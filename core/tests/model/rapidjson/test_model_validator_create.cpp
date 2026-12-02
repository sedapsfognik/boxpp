// Tests for the static Validator::create<Reader> API - RapidJSON version

#include <boxpp/adapters/pistache/url_params_reader.hpp>
#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/UserProfile.hpp"
#include "models/UserProfileValidator.hpp"

#include <gtest/gtest.h>
#include <rapidjson/document.h>

namespace {

TEST(ModelValidatorCreateTest, CreateFromJsonStringSucceeds) {
  std::string json = R"({
    "street": "123 Main St",
    "city": "Springfield",
    "zipcode": "12345"
  })";

  auto [address, error] =
      AddressValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_FALSE(error.has_value());
  ASSERT_NE(address, nullptr);
  EXPECT_EQ(address->city(), "Springfield");
  EXPECT_EQ(address->street().value_or(""), "123 Main St");
  EXPECT_EQ(address->zipcode().value_or(""), "12345");
}

TEST(ModelValidatorCreateTest, CreateFromJsonStringWithValidationErrorFails) {
  std::string json = R"({
    "street": "A",
    "zipcode": "bad"
  })";

  auto [address, error] =
      AddressValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(address, nullptr);
  // Error should mention the validation failures
  EXPECT_NE(error->find("street"), std::string::npos);
  EXPECT_NE(error->find("city"), std::string::npos);
}

TEST(ModelValidatorCreateTest, CreateFromJsonStringWithInvalidJsonFails) {
  std::string invalidJson = "{ not valid json }";

  auto [address, error] =
      AddressValidator::create<boxpp::RapidJsonReader>(invalidJson);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(address, nullptr);
}

TEST(ModelValidatorCreateTest, CreateFromUrlParamsSucceeds) {
  std::string params = "street=123%20Main%20St&city=Springfield&zipcode=12345";

  auto [address, error] =
      AddressValidator::create<boxpp::UrlParamsReader>(params);

  EXPECT_FALSE(error.has_value());
  ASSERT_NE(address, nullptr);
  EXPECT_EQ(address->city(), "Springfield");
}

TEST(ModelValidatorCreateTest, CreateComplexModelFromJsonSucceeds) {
  std::string json = R"({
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

  auto [user, error] =
      UserProfileValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_FALSE(error.has_value()) << "Error: " << error.value_or("");
  ASSERT_NE(user, nullptr);
  EXPECT_EQ(user->userId(), 42);
  EXPECT_EQ(user->username(), "alice");
  EXPECT_EQ(user->email(), "alice@example.com");
  EXPECT_TRUE(user->isActive());
}

TEST(ModelValidatorCreateTest, CreateWithMissingRequiredFieldsFails) {
  std::string json = R"({
    "username": "alice"
  })";

  auto [user, error] =
      UserProfileValidator::create<boxpp::RapidJsonReader>(json);

  EXPECT_TRUE(error.has_value());
  EXPECT_EQ(user, nullptr);
  // Should mention missing required fields
  EXPECT_NE(error->find("userId"), std::string::npos);
}

// ============================================================================
// Write API Tests
// ============================================================================

TEST(ModelValidatorWriteTest, WriteToJsonSucceeds) {
  // First create a valid address
  auto [address, createError] =
      AddressValidator::create("123 Main St", "Springfield", "12345");
  ASSERT_FALSE(createError.has_value());
  ASSERT_NE(address, nullptr);

  // Write to JSON using MIME type string
  auto result = AddressValidator::write<rapidjson::Document>(
      *address, "application/json");

  EXPECT_FALSE(result.error.has_value());
  auto &json = *result.data;
  EXPECT_STREQ(json["city"].GetString(), "Springfield");
  EXPECT_STREQ(json["street"].GetString(), "123 Main St");
  EXPECT_STREQ(json["zipcode"].GetString(), "12345");
}

TEST(ModelValidatorWriteTest, RoundTripJsonSucceeds) {
  std::string inputJson = R"({
    "street": "456 Elm St",
    "city": "Metropolis",
    "zipcode": "67890"
  })";

  // Create from JSON
  auto [address, createError] =
      AddressValidator::create<boxpp::RapidJsonReader>(inputJson);
  ASSERT_FALSE(createError.has_value());
  ASSERT_NE(address, nullptr);

  // Write back to JSON
  auto result = AddressValidator::write<rapidjson::Document>(
      *address, "application/json");
  ASSERT_FALSE(result.error.has_value());
  auto &json = *result.data;

  // Verify round-trip
  EXPECT_STREQ(json["city"].GetString(), "Metropolis");
  EXPECT_STREQ(json["street"].GetString(), "456 Elm St");
  EXPECT_STREQ(json["zipcode"].GetString(), "67890");
}

} // namespace
