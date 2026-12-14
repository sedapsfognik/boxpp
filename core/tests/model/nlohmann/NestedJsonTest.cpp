// boxpp::writeNestedJson and boxpp::JsonArrayText: how generated validators write
// nested models and array fields. The text must be what nlohmann::json writes for
// the same values (the validators wrote through nlohmann::json directly before).

#include "models/Address.hpp"
#include "models/AddressValidator.hpp"

#include <cstdint>
#include <string>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/model/JsonArrayText.hpp>
#include <boxpp/model/NestedJson.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace
{

enum class Small : std::uint8_t
{
  One = 1,
  Two = 2,
};

enum class Signed : std::int16_t
{
  Minus = -3,
};

std::shared_ptr<Address> address()
{
  const auto [model, error] =
    AddressValidator::create<boxpp::NlohmannJsonReader>(std::string(R"({"street": "1 Main St", "city": "Springfield", "zipcode": "12345"})"));
  EXPECT_FALSE(error.has_value());
  return model;
}

TEST(NestedJsonTest, ArrayOfValuesIsWhatNlohmannWrites)
{
  boxpp::JsonArrayText arr;
  arr.add(std::int8_t{-8});
  arr.add(std::int32_t{-32});
  arr.add(std::int64_t{-9007199254740993});
  arr.add(std::uint8_t{8});
  arr.add(std::uint64_t{18446744073709551615u});
  arr.add(true);
  arr.add(0.1);
  arr.add(0.1f);
  arr.add(std::string("text \"quoted\" ü"));
  arr.add(Small::Two);
  arr.add(Signed::Minus);

  const nlohmann::json expected = nlohmann::json::array({
    std::int8_t{-8},
    std::int32_t{-32},
    std::int64_t{-9007199254740993},
    std::uint8_t{8},
    std::uint64_t{18446744073709551615u},
    true,
    0.1,
    0.1f,
    std::string("text \"quoted\" ü"),
    Small::Two,
    Signed::Minus,
  });
  EXPECT_EQ(arr.str(), expected.dump());
}

TEST(NestedJsonTest, EmptyArray)
{
  const boxpp::JsonArrayText arr;
  EXPECT_EQ(arr.str(), "[]");
}

TEST(NestedJsonTest, NestedModelIsWhatTheJsonWriterWrites)
{
  const auto model    = address();
  const auto expected = AddressValidator::write<nlohmann::json>(*model, "application/json");
  ASSERT_TRUE(expected.ok());

  const auto nested = boxpp::writeNestedJson(
    [&model](boxpp::IDataWriter& writer)
    {
      return AddressValidator::write(*model, writer);
    });
  ASSERT_TRUE(nested.ok());
  ASSERT_TRUE(nested.data.has_value());
  EXPECT_EQ(*nested.data, expected.data->dump());

  boxpp::JsonArrayText arr;
  for (std::uint64_t i = 0; i < 2; ++i)
  {
    const auto error = arr.addModel(
      [&model](boxpp::IDataWriter& writer)
      {
        return AddressValidator::write(*model, writer);
      });
    EXPECT_FALSE(error.has_value());
  }
  EXPECT_EQ(arr.str(), nlohmann::json::array({*expected.data, *expected.data}).dump());
}

TEST(NestedJsonTest, AWriteErrorIsReturned)
{
  const auto failing = [](boxpp::IDataWriter&)
  {
    return boxpp::WriteResult<>{std::string("[city] broken"), std::nullopt};
  };
  const auto nested = boxpp::writeNestedJson(failing);
  EXPECT_FALSE(nested.ok());
  EXPECT_EQ(nested.error.value_or(""), "[city] broken");
  EXPECT_FALSE(nested.data.has_value());

  boxpp::JsonArrayText arr;
  EXPECT_EQ(arr.addModel(failing).value_or(""), "[city] broken");
  EXPECT_EQ(arr.str(), "[]");
}

} // namespace
