// Every generated model's toJson() in the RapidJSON configuration: its validator's write through
// RapidJSON, as compact text. RapidJSON keeps the order the validator writes, the spec's.

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"

#include <string>

#include <gtest/gtest.h>

namespace
{

TEST(ToJsonTest, IsWhatTheValidatorWritesInTheSpecsOrder)
{
  const AddressValidator::CreateResult created = AddressValidator::create(std::string("1 Main St"), std::string("Springfield"), std::string("12345"));
  ASSERT_TRUE(created.model) << created.error.value_or("");
  EXPECT_EQ(created.model->toJson(), R"({"street":"1 Main St","city":"Springfield","zipcode":"12345"})");
}

} // namespace
