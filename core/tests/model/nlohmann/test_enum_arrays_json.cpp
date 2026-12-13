// An array of enums is a std::vector of the enum, each element read and written like a scalar
// field of that enum: a string_enum as its name, an integer_enum as its number. An element the
// enum doesn't have is an error naming its index.

#include "models/Clearance.hpp"
#include "models/ClearanceValidator.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <type_traits>

namespace
{

static_assert(std::is_same_v<decltype(std::declval<const Clearance&>().roles()), const std::vector<boxpp::UserRole>&>);
static_assert(std::is_same_v<decltype(std::declval<const Clearance&>().statuses()), const std::optional<std::vector<boxpp::UserStatus>>&>);

ClearanceValidator::CreateResult read(const std::string& text) noexcept
{
  return ClearanceValidator::create<boxpp::NlohmannJsonReader>(text);
}

TEST(EnumArraysJsonTest, ReadsNamesAndNumbers)
{
  const auto [clearance, error] = read(R"({"user_id": 5, "roles": ["Admin", "Guest"], "statuses": [2, 4]})");
  ASSERT_TRUE(clearance) << error.value_or("");
  EXPECT_TRUE(clearance->roles() == (std::vector<boxpp::UserRole>{boxpp::UserRole::Admin, boxpp::UserRole::Guest}));
  ASSERT_TRUE(clearance->statuses().has_value());
  EXPECT_TRUE(*clearance->statuses() == (std::vector<boxpp::UserStatus>{boxpp::UserStatus::Active, boxpp::UserStatus::Deactivated}));
}

TEST(EnumArraysJsonTest, AnOptionalArrayMayBeAbsentARequiredOneMayNot)
{
  const auto [clearance, error] = read(R"({"user_id": 5, "roles": []})");
  ASSERT_TRUE(clearance) << error.value_or("");
  EXPECT_TRUE(clearance->roles().empty());
  EXPECT_FALSE(clearance->statuses().has_value());

  const auto [missing, missingError] = read(R"({"user_id": 5})");
  EXPECT_FALSE(missing);
  ASSERT_TRUE(missingError.has_value());
  EXPECT_NE(missingError->find("roles"), std::string::npos) << *missingError;
}

TEST(EnumArraysJsonTest, AnUnknownValueIsAnErrorNamingItsIndex)
{
  const auto [badName, nameError] = read(R"({"user_id": 5, "roles": ["Admin", "Root"]})");
  EXPECT_FALSE(badName);
  ASSERT_TRUE(nameError.has_value());
  EXPECT_NE(nameError->find("[roles][1] has invalid enum value: Root"), std::string::npos) << *nameError;

  const auto [badNumber, numberError] = read(R"({"user_id": 5, "roles": [], "statuses": [99]})");
  EXPECT_FALSE(badNumber);
  ASSERT_TRUE(numberError.has_value());
  EXPECT_NE(numberError->find("[statuses][0] has invalid enum value: 99"), std::string::npos) << *numberError;

  const auto [wrongKind, kindError] = read(R"({"user_id": 5, "roles": [], "statuses": ["Active"]})");
  EXPECT_FALSE(wrongKind) << "an integer_enum element is a number";
  ASSERT_TRUE(kindError.has_value());
  EXPECT_NE(kindError->find("[statuses][0]"), std::string::npos) << *kindError;
}

TEST(EnumArraysJsonTest, AValueTheEnumDoesNotHaveIsRefusedInMemoryToo)
{
  // A cast can make any value of the underlying type; create() takes only the enum's own.
  const auto user = boxpp::UserId::create(5);
  ASSERT_TRUE(user.value.has_value());
  const auto [clearance, error] = ClearanceValidator::create({*user.value, {boxpp::UserRole::User, static_cast<boxpp::UserRole>(9)}});
  EXPECT_FALSE(clearance);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("[roles][1] has invalid enum value: 9"), std::string::npos) << *error;
}

TEST(EnumArraysJsonTest, WritesNamesAndNumbersAndReadsThemBack)
{
  const auto [clearance, error] = read(R"({"user_id": 5, "roles": ["Moderator", "User"], "statuses": [1, 3]})");
  ASSERT_TRUE(clearance) << error.value_or("");
  const auto written = ClearanceValidator::write<nlohmann::json>(*clearance, "application/json");
  ASSERT_TRUE(written.data.has_value()) << written.error.value_or("");
  EXPECT_EQ(written.data->at("roles"), (nlohmann::json{"Moderator", "User"}));
  EXPECT_EQ(written.data->at("statuses"), (nlohmann::json{1, 3}));

  const auto [again, againError] = read(written.data->dump());
  ASSERT_TRUE(again) << againError.value_or("");
  EXPECT_TRUE(*again == *clearance) << written.data->dump();
}

} // namespace
