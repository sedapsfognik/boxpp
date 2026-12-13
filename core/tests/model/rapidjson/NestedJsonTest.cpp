// Nested models and array fields in the RapidJSON configuration: generated validators
// write them as JSON text (boxpp::writeNestedJson / boxpp::JsonArrayText, with
// RapidJSON) handed to RapidJsonWriter::setRawJsonField.

#include "models/Dog.hpp"
#include "models/DogValidator.hpp"
#include "support/rapidjson/RapidJsonAccess.hpp"

#include <cstdint>
#include <string>

#include <boxpp/adapters/json/RapidJsonReader.hpp>
#include <boxpp/adapters/json/RapidJsonWriter.hpp>
#include <boxpp/model/JsonArrayText.hpp>
#include <boxpp/model/NestedJson.hpp>
#include <gtest/gtest.h>
#include <rapidjson/document.h>

namespace
{

using boxpp::test::boolOf;
using boxpp::test::doubleOf;
using boxpp::test::elementOf;
using boxpp::test::int64Of;
using boxpp::test::memberOf;
using boxpp::test::stringOf;
using boxpp::test::uint64Of;

rapidjson::Document parse(const std::string& text)
{
  rapidjson::Document document;
  document.Parse(text.c_str(), text.size());
  EXPECT_FALSE(document.HasParseError()) << text;
  return document;
}

TEST(RapidJsonNestedTest, AModelWithANestedModelAndAnArrayIsWritten)
{
  const std::string json  = R"({"id": 7, "name": "Rex", "legs": 4, "breed": "border-collie", "friends": [1, 2],
                               "home": {"street": "1 Main St", "city": "Springfield", "zipcode": "12345"}})";
  const auto [dog, error] = DogValidator::create<boxpp::RapidJsonReader>(json);
  ASSERT_TRUE(dog) << error.value_or("");
  ASSERT_EQ(dog->friends().size(), 2u) << "read";

  rapidjson::Document out;
  boxpp::RapidJsonWriter writer(out);
  const auto written = DogValidator::write(*dog, writer);
  ASSERT_TRUE(written.ok()) << written.error.value_or("");

  const auto* const home = memberOf(&out, "home");
  ASSERT_TRUE(home != nullptr && home->IsObject());
  EXPECT_STREQ(stringOf(memberOf(home, "city")), "Springfield");
  const auto* const friends = memberOf(&out, "friends");
  ASSERT_TRUE(friends != nullptr && friends->IsArray());
  ASSERT_EQ(friends->Size(), 2u);
  EXPECT_EQ(uint64Of(elementOf(friends, 0)), 1u);
  EXPECT_EQ(uint64Of(elementOf(friends, 1)), 2u);
}

TEST(RapidJsonNestedTest, ArrayValues)
{
  boxpp::JsonArrayText arr;
  arr.add(std::int32_t{-32});
  arr.add(std::uint64_t{18446744073709551615u});
  arr.add(true);
  arr.add(0.5);
  arr.add(std::string("text \"quoted\""));
  const auto doc = parse(arr.str());
  ASSERT_TRUE(doc.IsArray());
  ASSERT_EQ(doc.Size(), 5u);
  EXPECT_EQ(int64Of(elementOf(&doc, 0)), -32);
  EXPECT_EQ(uint64Of(elementOf(&doc, 1)), 18446744073709551615u);
  EXPECT_EQ(boolOf(elementOf(&doc, 2)), true);
  const auto half = doubleOf(elementOf(&doc, 3));
  ASSERT_TRUE(half.has_value());
  EXPECT_DOUBLE_EQ(*half, 0.5);
  EXPECT_STREQ(stringOf(elementOf(&doc, 4)), "text \"quoted\"");
}

TEST(RapidJsonNestedTest, AWriteErrorIsReturned)
{
  const auto failing = [](boxpp::IDataWriter&)
  {
    return boxpp::WriteResult<>{std::string("[city] broken"), std::nullopt};
  };
  EXPECT_EQ(boxpp::writeNestedJson(failing).error.value_or(""), "[city] broken");
  boxpp::JsonArrayText arr;
  EXPECT_EQ(arr.addModel(failing).value_or(""), "[city] broken");
  EXPECT_EQ(arr.str(), "[]");
}

TEST(RapidJsonNestedTest, RawJsonFieldIsParsedAndCopied)
{
  rapidjson::Document out;
  boxpp::RapidJsonWriter writer(out);
  EXPECT_FALSE(writer.setRawJsonField("tags", R"(["a", {"b": 1}])").has_value());
  EXPECT_TRUE(writer.setRawJsonField("bad", "{oops").has_value());
  const auto* const tags = memberOf(&out, "tags");
  ASSERT_TRUE(tags != nullptr && tags->IsArray());
  EXPECT_STREQ(stringOf(elementOf(tags, 0)), "a");
  EXPECT_EQ(int64Of(memberOf(elementOf(tags, 1), "b")), 1);
  EXPECT_FALSE(out.HasMember("bad"));
}

} // namespace
