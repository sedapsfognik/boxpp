// Nested models and array fields in the RapidJSON configuration: generated validators
// write them as JSON text (boxpp::writeNestedJson / boxpp::JsonArrayText, with
// RapidJSON) handed to RapidJsonWriter::setRawJsonField.

#include "models/Dog.hpp"
#include "models/DogValidator.hpp"

#include <cstdint>
#include <string>

#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#include <boxpp/adapters/json/rapidjson/rapidjson_writer.hpp>
#include <boxpp/model/nested_json.hpp>
#include <gtest/gtest.h>
#include <rapidjson/document.h>

namespace
{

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

  ASSERT_TRUE(out.HasMember("home") && out["home"].IsObject());
  EXPECT_STREQ(out["home"]["city"].GetString(), "Springfield");
  ASSERT_TRUE(out.HasMember("friends") && out["friends"].IsArray());
  ASSERT_EQ(out["friends"].Size(), 2u);
  EXPECT_EQ(out["friends"][0].GetUint64(), 1u);
  EXPECT_EQ(out["friends"][1].GetUint64(), 2u);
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
  EXPECT_EQ(doc[0].GetInt64(), -32);
  EXPECT_EQ(doc[1].GetUint64(), 18446744073709551615u);
  EXPECT_TRUE(doc[2].GetBool());
  EXPECT_DOUBLE_EQ(doc[3].GetDouble(), 0.5);
  EXPECT_STREQ(doc[4].GetString(), "text \"quoted\"");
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
  ASSERT_TRUE(out["tags"].IsArray());
  EXPECT_STREQ(out["tags"][0].GetString(), "a");
  EXPECT_EQ(out["tags"][1]["b"].GetInt(), 1);
  EXPECT_FALSE(out.HasMember("bad"));
}

} // namespace
