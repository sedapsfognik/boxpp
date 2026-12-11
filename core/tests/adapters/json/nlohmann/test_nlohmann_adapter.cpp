#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/UserProfile.hpp"
#include "models/UserProfileValidator.hpp"
#include "nlohmann/json.hpp"
#include "utils/nlohmann_access.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>

using json = nlohmann::json;

namespace
{

json createValidProfile()
{
  // Optional array fields (tags, scores, previousAddresses) are left
  // unset here; dedicated tests exercise their validation.
  return json{{"userId", 42},
              {"username", "john_doe"},
              {"email", "john@example.com"},
              {"age", 30},
              {"score", 5000},
              {"isActive", true},
              {"status", "active"},
              {"address", {{"street", "123 Main St"}, {"city", "Springfield"}, {"zipcode", "12345"}}}};
}

TEST(NlohmannAdapterTest, ValidUserProfilePassesValidation)
{
  const auto validProfile = createValidProfile();

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(validProfile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, MissingRequiredFieldFailsValidation)
{
  const json invalidProfile{{"username", "john_doe"}, {"email", "john@example.com"}, {"age", 30}, {"score", 5000}, {"isActive", true}};

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("[userId]"), std::string::npos);
}

TEST(NlohmannAdapterTest, InvalidEmailFailsValidation)
{
  auto invalidProfile = createValidProfile();
  boxpp::test::setMember(invalidProfile, "email", "invalid-email");

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NlohmannAdapterTest, InvalidNestedAddressFailsValidation)
{
  auto invalidProfile = createValidProfile();
  // Remove a required field from the nested address object
  boxpp::test::setMember(invalidProfile, "address", json{{"street", "123 Main St"}, {"zipcode", "12345"}});

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(invalidProfile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

TEST(NlohmannAdapterTest, ValidNestedAddressPassesValidation)
{
  auto validProfile = createValidProfile();

  // Explicitly ensure address is a well-formed Address object
  boxpp::test::setMember(validProfile, "address", json{{"street", "456 Elm St"}, {"city", "Metropolis"}, {"zipcode", "67890"}});

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(validProfile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, ArrayFieldsOnUserProfileValidateCorrectly)
{
  auto profile = createValidProfile();

  boxpp::test::setMember(profile, "tags", json::array({"vip", "highroller"}));
  boxpp::test::setMember(profile, "scores", json::array({100, 200, 300}));
  boxpp::test::setMember(profile,
                         "previousAddresses",
                         json::array({json{{"street", "111 First St"}, {"city", "Springfield"}, {"zipcode", "12345"}},
                                      json{{"street", "222 Second St"}, {"city", "Metropolis"}, {"zipcode", "54321"}}}));

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(profile.dump());
  EXPECT_TRUE(model != nullptr);
  EXPECT_FALSE(error.has_value());
}

TEST(NlohmannAdapterTest, InvalidArrayElementFailsValidationOnUserProfile)
{
  auto profile = createValidProfile();

  // tags array contains a non-string element
  boxpp::test::setMember(profile, "tags", json::array({"vip", 42, "highroller"}));

  // scores array contains a non-integer element
  boxpp::test::setMember(profile, "scores", json::array({100, "not-a-number", 300}));

  // previousAddresses contains an Address missing required field "city"
  boxpp::test::setMember(
    profile,
    "previousAddresses",
    json::array({json{{"street", "111 First St"}, {"city", "Springfield"}, {"zipcode", "12345"}}, json{{"street", "222 Second St"}, {"zipcode", "54321"}}}));

  const auto [model, error] = UserProfileValidator::create<boxpp::NlohmannJsonReader>(profile.dump());
  EXPECT_TRUE(model == nullptr);
  EXPECT_TRUE(error.has_value());
}

} // namespace
