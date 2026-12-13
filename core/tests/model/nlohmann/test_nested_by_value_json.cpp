// Reading and writing nested models held by value: a required one must be there (it can't be
// null in the model), an optional one may be absent, a required nullable one must be there but
// may be null; what a model writes reads back as an equal model.

#include "models/Shipment.hpp"
#include "models/ShipmentValidator.hpp"

#include <string>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

TEST(NestedByValueJsonTest, ReadsNestedModelsIntoValues)
{
  const auto [shipment, error] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(
    std::string(R"({"id": 3, "destination": {"city": "Springfield"}, "return_to": null, "weights": [1.5]})"));
  ASSERT_TRUE(shipment) << error.value_or("");
  EXPECT_EQ(shipment->destination().city(), "Springfield");
  EXPECT_FALSE(shipment->origin().has_value());
  EXPECT_FALSE(shipment->return_to().has_value());
}

TEST(NestedByValueJsonTest, ARequiredNestedModelMustBeThere)
{
  for (const std::string text : {R"({"id": 3, "return_to": null})", R"({"id": 3, "destination": null, "return_to": null})"})
  {
    const auto [shipment, error] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(text);
    EXPECT_FALSE(shipment) << text;
    ASSERT_TRUE(error.has_value()) << text;
    EXPECT_NE(error->find("[destination] is required"), std::string::npos) << *error;
  }
}

TEST(NestedByValueJsonTest, ARequiredNullableNestedModelMustBeThereButMayBeNull)
{
  const auto [shipment, error] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"id": 3, "destination": {"city": "Springfield"}})"));
  EXPECT_FALSE(shipment);
  ASSERT_TRUE(error.has_value());
  EXPECT_NE(error->find("[return_to] is required"), std::string::npos) << *error;
}

TEST(NestedByValueJsonTest, AnInvalidNestedModelIsAnError)
{
  const auto [shipment, error] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(
    std::string(R"({"id": 3, "destination": {"city": "Springfield"}, "origin": {"street": "x"}, "return_to": null})"));
  EXPECT_FALSE(shipment);
  EXPECT_TRUE(error.has_value());
}

TEST(NestedByValueJsonTest, WhatAModelWritesReadsBackEqual)
{
  for (const std::string& text : {
         std::string(R"({"id": 3, "destination": {"city": "Springfield"}, "return_to": null})"),
         std::string(R"({"id": 4, "destination": {"city": "Springfield", "zipcode": "12345"}, "origin": {"city": "Shelbyville"},
                         "return_to": {"city": "Capital City"}, "weights": [1.5, 2.25], "label": "fragile"})"),
       })
  {
    const auto [shipment, error] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(text);
    ASSERT_TRUE(shipment) << error.value_or("");
    const auto written = ShipmentValidator::write<nlohmann::json>(*shipment, "application/json");
    ASSERT_TRUE(written.data.has_value()) << written.error.value_or("");
    const auto [again, againError] = ShipmentValidator::create<boxpp::NlohmannJsonReader>(written.data->dump());
    ASSERT_TRUE(again) << againError.value_or("");
    EXPECT_TRUE(*again == *shipment) << written.data->dump();
  }
}

} // namespace
