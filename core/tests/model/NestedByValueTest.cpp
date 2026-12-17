// A model holds the models it nests by value: a required one is a plain member, an optional or
// nullable one a std::optional, so a model is never half there. Every model compares field by
// field in the spec's order (==, !=, <), so it can key a std::map and be compared in tests.

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"
#include "models/Shipment.hpp"
#include "models/ShipmentValidator.hpp"

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <type_traits>

namespace
{

Address::Ptr address(const std::string& city) noexcept
{
  return AddressValidator::create(std::nullopt, city, std::nullopt).model;
}

TEST(NestedByValueTest, GettersHandOutValuesNotPointers)
{
  static_assert(std::is_same_v<decltype(std::declval<const Shipment&>().destination()), const Address&>);
  static_assert(std::is_same_v<decltype(std::declval<const Shipment&>().origin()), const std::optional<Address>&>);
  static_assert(std::is_same_v<decltype(std::declval<const Shipment&>().return_to()), const std::optional<Address>&>);
  static_assert(std::is_same_v<decltype(std::declval<const Shipment&>().weights()), const std::optional<std::vector<double>>&>);
}

TEST(NestedByValueTest, CreateTakesTheFieldsInTheSpecsOrder)
{
  const auto to   = address("Springfield");
  const auto from = address("Shelbyville");
  ASSERT_TRUE(to && from);

  // id, destination, origin, return_to, weights, label: nested models where the spec puts them
  const auto [shipment, error] = ShipmentValidator::create(7, *to, *from, std::nullopt, std::vector<double>{1.5, 2.0}, std::string("fragile"));
  ASSERT_TRUE(shipment) << error.value_or("");
  EXPECT_EQ(shipment->id(), 7u);
  EXPECT_EQ(shipment->destination().city(), "Springfield");
  ASSERT_TRUE(shipment->origin().has_value());
  EXPECT_EQ(shipment->origin()->city(), "Shelbyville");
  EXPECT_FALSE(shipment->return_to().has_value());
  EXPECT_EQ(shipment->label(), std::optional<std::string>("fragile"));
}

TEST(NestedByValueTest, ANestedModelIsACopy)
{
  const auto to = address("Springfield");
  ASSERT_TRUE(to);
  const auto [shipment, error] = ShipmentValidator::create(1, *to, std::nullopt, std::nullopt, std::nullopt, std::nullopt);
  ASSERT_TRUE(shipment) << error.value_or("");
  EXPECT_TRUE(shipment->destination() == *to);
  EXPECT_NE(&shipment->destination(), to.get()) << "the shipment holds its own Address";
}

TEST(NestedByValueTest, EqualWhenEveryFieldIs)
{
  const auto to    = address("Springfield");
  const auto other = address("Capital City");
  ASSERT_TRUE(to && other);
  const auto a = ShipmentValidator::create(1, *to, std::nullopt, *to, std::vector<double>{1.0}, std::nullopt).model;
  const auto b = ShipmentValidator::create(1, *to, std::nullopt, *to, std::vector<double>{1.0}, std::nullopt).model;
  const auto c = ShipmentValidator::create(1, *other, std::nullopt, *to, std::vector<double>{1.0}, std::nullopt).model;
  const auto d = ShipmentValidator::create(1, *to, std::nullopt, std::nullopt, std::vector<double>{1.0}, std::nullopt).model;
  ASSERT_TRUE(a && b && c && d);

  EXPECT_TRUE(*a == *b);
  EXPECT_FALSE(*a != *b);
  EXPECT_FALSE(*a == *c) << "a nested model's field differs";
  EXPECT_TRUE(*a != *c);
  EXPECT_FALSE(*a == *d) << "a present nested model is not an absent one";
}

TEST(NestedByValueTest, OrderedLexicographicallyInTheSpecsOrder)
{
  const auto springfield = address("Springfield");
  const auto capital     = address("Capital City");
  ASSERT_TRUE(springfield && capital);
  const auto first  = ShipmentValidator::create(1, *springfield, std::nullopt, std::nullopt, std::nullopt, std::nullopt).model;
  const auto second = ShipmentValidator::create(2, *capital, std::nullopt, std::nullopt, std::nullopt, std::nullopt).model;
  const auto sameId = ShipmentValidator::create(1, *capital, std::nullopt, std::nullopt, std::nullopt, std::nullopt).model;
  const auto origin = ShipmentValidator::create(1, *capital, *capital, std::nullopt, std::nullopt, std::nullopt).model;
  ASSERT_TRUE(first && second && sameId && origin);

  EXPECT_TRUE(*first < *second) << "id decides first, whatever the destination";
  EXPECT_FALSE(*second < *first);
  EXPECT_TRUE(*sameId < *first) << "the same id: the destination decides (Capital City < Springfield)";
  EXPECT_TRUE(*sameId < *origin) << "an absent origin orders before a present one";
  EXPECT_FALSE(*first < *first);
}

TEST(NestedByValueTest, AModelKeysAMap)
{
  const auto springfield = address("Springfield");
  const auto capital     = address("Capital City");
  const auto again       = address("Springfield");
  ASSERT_TRUE(springfield && capital && again);

  std::map<Address, std::int32_t> visits;
  visits.emplace(*springfield, 1);
  visits.emplace(*capital, 2);
  EXPECT_FALSE(visits.emplace(*again, 3).second) << "an equal Address is the same key";
  EXPECT_EQ(visits.size(), 2u);
  const auto found = visits.find(*springfield);
  ASSERT_NE(found, visits.end());
  EXPECT_EQ(found->second, 1);

  const auto a = ShipmentValidator::create(1, *springfield, std::nullopt, std::nullopt, std::nullopt, std::nullopt).model;
  const auto b = ShipmentValidator::create(1, *springfield, *capital, std::nullopt, std::nullopt, std::nullopt).model;
  ASSERT_TRUE(a && b);
  std::map<Shipment, std::string> notes;
  notes.emplace(*a, "plain");
  notes.emplace(*b, "with origin");
  EXPECT_EQ(notes.size(), 2u);
  const auto withOrigin = notes.find(*b);
  ASSERT_NE(withOrigin, notes.end());
  EXPECT_EQ(withOrigin->second, "with origin");
}

TEST(NestedByValueTest, ANumberIsNeverNaN)
{
  // NaN equals nothing, so a model holding one couldn't be compared: no field takes it.
  const auto to = address("Springfield");
  ASSERT_TRUE(to);

  const auto [shipment, error] =
    ShipmentValidator::create(1, *to, std::nullopt, std::nullopt, std::vector<double>{1.0, std::numeric_limits<double>::quiet_NaN()}, std::nullopt);

  EXPECT_FALSE(shipment);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("[weights][1]"), std::string::npos) << *error;
}

} // namespace
