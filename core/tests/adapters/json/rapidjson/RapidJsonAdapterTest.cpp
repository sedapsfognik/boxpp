#include <cstdint>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include "support/rapidjson/RapidJsonAccess.hpp"

#include <boxpp/adapters/json/RapidJsonReader.hpp>
#include <boxpp/adapters/json/RapidJsonWriter.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#define JSON_READER_CLASS RapidJsonReader
#define JSON_WRITER_CLASS RapidJsonWriter
#else
#include "support/NlohmannAccess.hpp"

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <nlohmann/json.hpp>
#define JSON_READER_CLASS NlohmannJsonReader
#define JSON_WRITER_CLASS NlohmannJsonWriter
#endif

#include <boxpp/adapters/DataReaderFactory.hpp>
#include <boxpp/adapters/DataWriterFactory.hpp>

using namespace boxpp;

TEST(JsonAdapterLegacyTest, ParsesSimpleJson)
{
  const std::string json = R"({"name": "Alice", "age": 30, "active": true})";
  const JSON_READER_CLASS reader(json);

  std::optional<std::string> name;
  EXPECT_FALSE(reader.getStringField("name", name).has_value());
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(name.value(), "Alice");

  std::optional<int32_t> age;
  EXPECT_FALSE(reader.getInt32Field("age", age).has_value());
  ASSERT_TRUE(age.has_value());
  EXPECT_EQ(age.value(), 30);

  std::optional<bool> active;
  EXPECT_FALSE(reader.getBoolField("active", active).has_value());
  ASSERT_TRUE(active.has_value());
  EXPECT_TRUE(active.value());
}

TEST(JsonAdapterLegacyTest, HandlesInvalidJson)
{
  const std::string json = R"({invalid json})";
  const JSON_READER_CLASS reader(json);

  std::optional<std::string> name;
  const std::optional<std::string> error = reader.getStringField("name", name);
  EXPECT_TRUE(error.has_value());
  EXPECT_NE(error->find("Invalid JSON"), std::string::npos);
}

TEST(JsonAdapterLegacyTest, HandlesMissingFields)
{
  const std::string json = R"({"name": "Bob"})";
  const JSON_READER_CLASS reader(json);

  std::optional<int32_t> age;
  const std::optional<std::string> err = reader.getInt32Field("age", age);
  EXPECT_FALSE(err.has_value()); // Missing field no longer returns error
  EXPECT_FALSE(age.has_value()); // Value is nullopt
}

TEST(JsonAdapterLegacyTest, HandlesTypeConversions)
{
  const std::string json = R"({"value": 42})";
  const JSON_READER_CLASS reader(json);

  // Test narrowing to smaller types
  std::optional<int8_t> val8;
  EXPECT_FALSE(reader.getInt8Field("value", val8).has_value());
  ASSERT_TRUE(val8.has_value());
  EXPECT_EQ(val8.value(), 42);

  std::optional<int16_t> val16;
  EXPECT_FALSE(reader.getInt16Field("value", val16).has_value());
  ASSERT_TRUE(val16.has_value());
  EXPECT_EQ(val16.value(), 42);

  std::optional<int64_t> val64;
  EXPECT_FALSE(reader.getInt64Field("value", val64).has_value());
  ASSERT_TRUE(val64.has_value());
  EXPECT_EQ(val64.value(), 42);
}

TEST(JsonAdapterLegacyTest, HandlesFloatingPoint)
{
  const std::string json = R"({"pi": 3.14159, "e": 2.71828})";
  const JSON_READER_CLASS reader(json);

  std::optional<double> pi;
  EXPECT_FALSE(reader.getF64Field("pi", pi).has_value());
  ASSERT_TRUE(pi.has_value());
  EXPECT_NEAR(pi.value(), 3.14159, 0.00001);

  std::optional<float> e;
  EXPECT_FALSE(reader.getF32Field("e", e).has_value());
  ASSERT_TRUE(e.has_value());
  EXPECT_NEAR(e.value(), 2.71828f, 0.00001f);
}

TEST(JsonAdapterLegacyTest, HandlesArrays)
{
  const std::string json = R"({"items": [{"name": "item1"}, {"name": "item2"}, {"name": "item3"}]})";
  const JSON_READER_CLASS reader(json);

  EXPECT_FALSE(reader.isArrayField("items").has_value());

  std::uint64_t size = 0;
  EXPECT_FALSE(reader.getArrayFieldSize("items", size).has_value());
  EXPECT_EQ(size, 3);

  const std::unique_ptr<boxpp::IDataReader> elem = reader.getArrayFieldElement("items", 1);
  ASSERT_NE(elem, nullptr);

  std::optional<std::string> name;
  EXPECT_FALSE(elem->getStringField("name", name).has_value());
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(name.value(), "item2");
}

TEST(JsonAdapterLegacyTest, HandlesNestedObjects)
{
  const std::string json = R"({"person": {"name": "Charlie", "age": 25}})";
  const JSON_READER_CLASS reader(json);

  EXPECT_FALSE(reader.isNestedObjectField("person").has_value());

  const std::unique_ptr<boxpp::IDataReader> nested = reader.getNestedObjectField("person");
  ASSERT_NE(nested, nullptr);

  std::optional<std::string> name;
  EXPECT_FALSE(nested->getStringField("name", name).has_value());
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(name.value(), "Charlie");

  std::optional<int32_t> age;
  EXPECT_FALSE(nested->getInt32Field("age", age).has_value());
  ASSERT_TRUE(age.has_value());
  EXPECT_EQ(age.value(), 25);
}

TEST(JsonAdapterLegacyTest, CreatesSimpleJson)
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  JSON_WRITER_CLASS writer(doc);
#else
  nlohmann::json json;
  JSON_WRITER_CLASS writer(json);
#endif

  EXPECT_FALSE(writer.setStringField("name", "Dave").has_value());
  EXPECT_FALSE(writer.setInt32Field("age", 35).has_value());
  EXPECT_FALSE(writer.setBoolField("active", false).has_value());

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> rapidWriter(buffer);
  doc.Accept(rapidWriter);
  const std::string jsonStr = buffer.GetString();
#else
  const std::string jsonStr = json.dump();
#endif

  // Parse back to verify
  const JSON_READER_CLASS reader(jsonStr);
  std::optional<std::string> name;
  std::optional<int32_t> age;
  std::optional<bool> active;

  EXPECT_FALSE(reader.getStringField("name", name).has_value());
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(name.value(), "Dave");

  EXPECT_FALSE(reader.getInt32Field("age", age).has_value());
  ASSERT_TRUE(age.has_value());
  EXPECT_EQ(age.value(), 35);

  EXPECT_FALSE(reader.getBoolField("active", active).has_value());
  ASSERT_TRUE(active.has_value());
  EXPECT_FALSE(active.value());
}

TEST(JsonAdapterLegacyTest, HandlesAllIntegerTypes)
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  JSON_WRITER_CLASS writer(doc);
#else
  nlohmann::json json;
  JSON_WRITER_CLASS writer(json);
#endif

  EXPECT_FALSE(writer.setInt8Field("i8", 127).has_value());
  EXPECT_FALSE(writer.setInt16Field("i16", 32000).has_value());
  EXPECT_FALSE(writer.setInt32Field("i32", 2000000).has_value());
  EXPECT_FALSE(writer.setInt64Field("i64", 9000000000LL).has_value());

  EXPECT_FALSE(writer.setUInt8Field("u8", 255).has_value());
  EXPECT_FALSE(writer.setUInt16Field("u16", 65000).has_value());
  EXPECT_FALSE(writer.setUInt32Field("u32", 4000000).has_value());
  EXPECT_FALSE(writer.setUInt64Field("u64", 18000000000ULL).has_value());

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> rapidWriter(buffer);
  doc.Accept(rapidWriter);
  const std::string jsonStr = buffer.GetString();
#else
  const std::string jsonStr = json.dump();
#endif

  // Verify we can read it back
  const JSON_READER_CLASS reader(jsonStr);
  std::optional<int8_t> i8;
  EXPECT_FALSE(reader.getInt8Field("i8", i8).has_value());
  ASSERT_TRUE(i8.has_value());
  EXPECT_EQ(i8.value(), 127);
}

TEST(JsonAdapterLegacyTest, WriterHandlesFloatingPoint)
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  JSON_WRITER_CLASS writer(doc);
#else
  nlohmann::json json;
  JSON_WRITER_CLASS writer(json);
#endif

  EXPECT_FALSE(writer.setF32Field("f32", 3.14f).has_value());
  EXPECT_FALSE(writer.setF64Field("f64", 2.71828).has_value());

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> rapidWriter(buffer);
  doc.Accept(rapidWriter);
  const std::string jsonStr = buffer.GetString();
#else
  const std::string jsonStr = json.dump();
#endif

  const JSON_READER_CLASS reader(jsonStr);
  std::optional<float> f32;
  std::optional<double> f64;

  EXPECT_FALSE(reader.getF32Field("f32", f32).has_value());
  ASSERT_TRUE(f32.has_value());
  EXPECT_NEAR(f32.value(), 3.14f, 0.01f);

  EXPECT_FALSE(reader.getF64Field("f64", f64).has_value());
  ASSERT_TRUE(f64.has_value());
  EXPECT_NEAR(f64.value(), 2.71828, 0.00001);
}

TEST(JsonFactoryLegacyTest, CreatesReaderFromFactory)
{
  const std::string json = R"({"test": "value"})";
  const auto reader      = DataReaderFactory::createReader("application/json", json);

  ASSERT_NE(reader, nullptr);

  std::optional<std::string> value;
  EXPECT_FALSE(reader->getStringField("test", value).has_value());
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(value.value(), "value");
}

TEST(JsonFactoryLegacyTest, CreatesWriterFromFactory)
{
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
  rapidjson::Document doc;
  const auto writer = DataWriterFactory::createWriter("application/json", doc);

  ASSERT_NE(writer, nullptr);
  EXPECT_EQ(writer->getMimeType(), "application/json");

  EXPECT_FALSE(writer->setStringField("key", "value").has_value());

  // Verify the value was written to the document
  ASSERT_TRUE(doc.IsObject());
  ASSERT_TRUE(doc.HasMember("key"));
  EXPECT_STREQ(boxpp::test::stringOf(boxpp::test::memberOf(&doc, "key")), "value");
#else
  nlohmann::json json;
  const auto writer = DataWriterFactory::createWriter("application/json", json);

  ASSERT_NE(writer, nullptr);
  EXPECT_EQ(writer->getMimeType(), "application/json");

  EXPECT_FALSE(writer->setStringField("key", "value").has_value());

  // Verify the value was written to the JSON object
  ASSERT_TRUE(json.is_object());
  ASSERT_TRUE(json.contains("key"));
  EXPECT_EQ(boxpp::test::memberOf(json, "key"), "value");
#endif
}
