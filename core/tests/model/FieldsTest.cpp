// Every model has a Fields aggregate: its fields in the spec's order, named as in the spec, with
// the model's member types. XValidator::create(const Fields&) validates like create(fields…), and
// fields() gives the values back, so code derives a changed model from one it has. core is C++17,
// so these build Fields in member order; the designated-initialiser form is at the end, compiled
// when the tests are C++20 (they are in the Docker build).

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/Clearance.hpp"
#include "models/ClearanceValidator.hpp"
#include "models/LeaveTableValidator.hpp"
#include "models/Shipment.hpp"
#include "models/ShipmentValidator.hpp"
#include "models/SqlItemListValidator.hpp"
#include "models/SqlItemValidator.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <type_traits>

namespace
{

// The model's member types, in the spec's order.
static_assert(std::is_aggregate_v<Shipment::Fields>);
static_assert(std::is_same_v<decltype(Shipment::Fields::id), uint64_t>);
static_assert(std::is_same_v<decltype(Shipment::Fields::destination), Address>);
static_assert(std::is_same_v<decltype(Shipment::Fields::origin), std::optional<Address>>);
static_assert(std::is_same_v<decltype(Shipment::Fields::weights), std::optional<std::vector<double>>>);
static_assert(std::is_same_v<decltype(Clearance::Fields::user_id), boxpp::UserId>);
static_assert(std::is_same_v<decltype(Clearance::Fields::roles), std::vector<boxpp::UserRole>>);

// A required model or strong type has no default: Fields without it doesn't compile.
static_assert(!std::is_default_constructible_v<Shipment::Fields>);
static_assert(!std::is_default_constructible_v<Clearance::Fields>);
static_assert(std::is_default_constructible_v<Address::Fields>);

Address::Ptr address(const std::string& city) noexcept
{
  return AddressValidator::create({std::nullopt, city}).model;
}

TEST(FieldsTest, OptionalFieldsStartAbsentAndArraysEmpty)
{
  const Address::Fields fields{};
  EXPECT_FALSE(fields.street.has_value());
  EXPECT_EQ(fields.city, "");
  EXPECT_FALSE(fields.zipcode.has_value());

  const auto to = address("Springfield");
  ASSERT_TRUE(to);
  const Shipment::Fields shipment{7, *to};
  EXPECT_FALSE(shipment.origin.has_value());
  EXPECT_FALSE(shipment.return_to.has_value());
  EXPECT_FALSE(shipment.weights.has_value());
  EXPECT_FALSE(shipment.label.has_value());
}

TEST(FieldsTest, CreateTakesTheFieldsAndValidatesThem)
{
  const auto to = address("Springfield");
  ASSERT_TRUE(to);
  const auto [shipment, error] = ShipmentValidator::create({7, *to, std::nullopt, std::nullopt, std::vector<double>{1.5}});
  ASSERT_TRUE(shipment) << error.value_or("");
  EXPECT_EQ(shipment->id(), 7u);
  EXPECT_EQ(shipment->destination().city(), "Springfield");
  EXPECT_EQ(shipment->weights(), std::optional<std::vector<double>>(std::vector<double>{1.5}));
  EXPECT_FALSE(shipment->label().has_value());

  const auto [bad, badError] = AddressValidator::create({std::nullopt, "Springfield", std::string("123")});
  EXPECT_FALSE(bad);
  ASSERT_TRUE(badError.has_value());
  EXPECT_NE(badError->find("[zipcode]"), std::string::npos) << *badError;
}

TEST(FieldsTest, CreateFromFieldsEqualsCreateFromPositions)
{
  const auto to = address("Springfield");
  ASSERT_TRUE(to);
  const auto byFields    = ShipmentValidator::create({1, *to, std::nullopt, *to}).model;
  const auto byPositions = ShipmentValidator::create(1, *to, std::nullopt, *to, std::nullopt, std::nullopt).model;
  ASSERT_TRUE(byFields && byPositions);
  EXPECT_TRUE(*byFields == *byPositions);
}

TEST(FieldsTest, FieldsGivesTheValuesBackToDeriveAChangedModel)
{
  const auto to   = address("Springfield");
  const auto from = address("Shelbyville");
  ASSERT_TRUE(to && from);
  const auto original = ShipmentValidator::create({3, *to, *from, std::nullopt, std::nullopt, std::string("fragile")}).model;
  ASSERT_TRUE(original);

  const auto same = ShipmentValidator::create(original->fields()).model;
  ASSERT_TRUE(same);
  EXPECT_TRUE(*same == *original) << "fields() is every value";

  auto changed       = original->fields();
  changed.id         = 4;
  changed.label      = std::nullopt;
  const auto derived = ShipmentValidator::create(changed).model;
  ASSERT_TRUE(derived);
  EXPECT_EQ(derived->id(), 4u);
  EXPECT_FALSE(derived->label().has_value());
  ASSERT_TRUE(derived->origin().has_value());
  EXPECT_EQ(derived->origin()->city(), "Shelbyville");
  EXPECT_EQ(original->id(), 3u) << "the original is untouched";
}

TEST(FieldsTest, AStrongTypeIsGivenAsItself)
{
  const auto user = boxpp::UserId::create(5);
  ASSERT_TRUE(user.value.has_value());
  const auto [clearance, error] = ClearanceValidator::create({*user.value, {boxpp::UserRole::Admin}});
  ASSERT_TRUE(clearance) << error.value_or("");
  EXPECT_TRUE(clearance->user_id() == *user.value);
  EXPECT_TRUE(clearance->roles() == std::vector<boxpp::UserRole>{boxpp::UserRole::Admin});
  EXPECT_FALSE(clearance->statuses().has_value());
}

TEST(FieldsTest, AModelWithOneFieldTakesABracedListAsFields)
{
  const auto [item, itemError] = SqlItemValidator::create(1, "pen", 2, 1.5, true, std::nullopt, std::chrono::system_clock::time_point{});
  ASSERT_TRUE(item) << itemError.value_or("");

  // {…} is the Fields; the one field itself is still taken as it is.
  const auto [list, listError] = SqlItemListValidator::create({std::vector<SqlItem>{*item}});
  ASSERT_TRUE(list) << listError.value_or("");
  EXPECT_EQ(list->items().size(), 1u);
  const auto [same, sameError] = SqlItemListValidator::create(std::vector<SqlItem>{*item});
  ASSERT_TRUE(same) << sameError.value_or("");
  EXPECT_TRUE(*same == *list);
  const auto [empty, emptyError] = SqlItemListValidator::create({});
  ASSERT_TRUE(empty) << emptyError.value_or("");
  EXPECT_TRUE(empty->items().empty());
}

TEST(FieldsTest, AModelWithoutFieldsTakesEmptyFields)
{
  const auto [leave, error] = LeaveTableValidator::create({});
  ASSERT_TRUE(leave) << error.value_or("");
  const auto [again, againError] = LeaveTableValidator::create(leave->fields());
  ASSERT_TRUE(again) << againError.value_or("");
  EXPECT_TRUE(*again == *leave);
}

#if __cplusplus >= 202002L
TEST(FieldsTest, DesignatedInitialisersNameOnlyWhatTheyMean)
{
  const auto [to, toError] = AddressValidator::create({.city = "Springfield"});
  ASSERT_TRUE(to) << toError.value_or("");

  const auto [shipment, error] = ShipmentValidator::create({
    .id          = 9,
    .destination = *to,
    .label       = "fragile",
  });

  ASSERT_TRUE(shipment) << error.value_or("");
  EXPECT_EQ(shipment->id(), 9u);
  EXPECT_FALSE(shipment->origin().has_value());
  EXPECT_EQ(shipment->label(), std::optional<std::string>("fragile"));

  const auto [list, listError] = SqlItemListValidator::create({.items = {}});
  ASSERT_TRUE(list) << listError.value_or("");
}
#endif

} // namespace
