#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/UserProfile.hpp"
#include "models/UserProfileValidator.hpp"
#include "nlohmann/json.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

namespace {

json createValidProfile() {
  json profile;
  profile["userId"] = 42;
  profile["username"] = "john_doe";
  profile["email"] = "john@example.com";
  profile["age"] = 30;
  profile["score"] = 5000;
  profile["isActive"] = true;
  profile["status"] = "active";
  profile["address"] = {
      {"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}};
  // Optional array fields (tags, scores, previousAddresses) are left
  // unset here; dedicated tests exercise their validation.
  return profile;
}

TEST(NlohmannAdapterTest, ValidUserProfilePassesValidation) {
  auto validProfile = createValidProfile();

  auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(
      validProfile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, MissingRequiredFieldFailsValidation) {
  json invalidProfile;
  invalidProfile["username"] = "john_doe";
  invalidProfile["email"] = "john@example.com";
  invalidProfile["age"] = 30;
  invalidProfile["score"] = 5000;
  invalidProfile["isActive"] = true;

  auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(
      invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("[userId]"), std::string::npos);
}

TEST(NlohmannAdapterTest, InvalidEmailFailsValidation) {
  auto invalidProfile = createValidProfile();
  invalidProfile["email"] = "invalid-email";

  auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(
      invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NlohmannAdapterTest, InvalidNestedAddressFailsValidation) {
  auto invalidProfile = createValidProfile();
  // Remove a required field from the nested address object
  invalidProfile["address"] = {{"street", "123 Main St"}, {"zipcode", "12345"}};

  auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(
      invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NlohmannAdapterTest, ValidNestedAddressPassesValidation) {
  auto validProfile = createValidProfile();

  // Explicitly ensure address is a well-formed Address object
  validProfile["address"] = {
      {"street", "456 Elm St"}, {"city", "Metropolis"}, {"zipcode", "67890"}};

  auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(
      validProfile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, ArrayFieldsOnUserProfileValidateCorrectly) {
  auto profile = createValidProfile();

  profile["tags"] = json::array({"vip", "highroller"});
  profile["scores"] = json::array({100, 200, 300});
  profile["previousAddresses"] = json::array({json{{"street", "111 First St"},
                                                   {"city", "Springfield"},
                                                   {"zipcode", "12345"}},
                                              json{{"street", "222 Second St"},
                                                   {"city", "Metropolis"},
                                                   {"zipcode", "54321"}}});

  auto [model, error] =
      UserProfileValidator::create<boxpp::NlohmannJsonReader>(profile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, InvalidArrayElementFailsValidationOnUserProfile) {
  auto profile = createValidProfile();

  // tags array contains a non-string element
  profile["tags"] = json::array({"vip", 42, "highroller"});

  // scores array contains a non-integer element
  profile["scores"] = json::array({100, "not-a-number", 300});

  // previousAddresses contains an Address missing required field "city"
  profile["previousAddresses"] =
      json::array({json{{"street", "111 First St"},
                        {"city", "Springfield"},
                        {"zipcode", "12345"}},
                   json{{"street", "222 Second St"}, {"zipcode", "54321"}}});

  auto [model, error] =
      UserProfileValidator::create<boxpp::NlohmannJsonReader>(profile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

} // namespace
