#pragma once

#include <cstdint>

// Test utility header that provides JSON reader/writer based on build
// configuration

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <boxpp/adapters/json/rapidjson/rapidjson_reader.hpp>
#include <boxpp/adapters/json/rapidjson/rapidjson_writer.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace boxpp::test
{

using JsonDocument = rapidjson::Document;
using JsonReader   = RapidJsonReader;
using JsonWriter   = RapidJsonWriter;

// Helper to create a RapidJSON document from a JSON string
inline JsonDocument parseJson(const char* jsonStr)
{
  JsonDocument doc;
  doc.Parse(jsonStr);
  return doc;
}

// Helper to set a string field
inline void setJsonField(JsonDocument& doc, const char* key, const char* value)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  rapidjson::Value v(value, doc.GetAllocator());
  doc.AddMember(k, v, doc.GetAllocator());
}

// Helper to set an int field
inline void setJsonField(JsonDocument& doc, const char* key, std::int32_t value)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  doc.AddMember(k, value, doc.GetAllocator());
}

// Helper to set a int64 field
inline void setJsonField(JsonDocument& doc, const char* key, std::int64_t value)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  doc.AddMember(k, value, doc.GetAllocator());
}

// Helper to set a double field
inline void setJsonField(JsonDocument& doc, const char* key, double value)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  doc.AddMember(k, value, doc.GetAllocator());
}

// Helper to set a bool field
inline void setJsonField(JsonDocument& doc, const char* key, bool value)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  doc.AddMember(k, value, doc.GetAllocator());
}

// Helper to set a null field
inline void setJsonFieldNull(JsonDocument& doc, const char* key)
{
  if (!doc.IsObject())
  {
    doc.SetObject();
  }
  rapidjson::Value k(key, doc.GetAllocator());
  rapidjson::Value v(rapidjson::kNullType);
  doc.AddMember(k, v, doc.GetAllocator());
}

// Helper to create an empty JSON object
inline JsonDocument createJsonObject()
{
  JsonDocument doc;
  doc.SetObject();
  return doc;
}

} // namespace boxpp::test

#elif defined(BOXPP_USE_NLOHMANNJSON_ADAPTER)

#include "utils/nlohmann_access.hpp"

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <nlohmann/json.hpp>

namespace boxpp::test
{

using JsonDocument = nlohmann::json;
using JsonReader   = NlohmannJsonReader;
using JsonWriter   = NlohmannJsonWriter;

// Helper to create a nlohmann::json document from a JSON string (a discarded value when it
// isn't JSON)
inline JsonDocument parseJson(const char* jsonStr)
{
  return nlohmann::json::parse(jsonStr, nullptr, false);
}

// Helper to set a string field
inline void setJsonField(JsonDocument& doc, const char* key, const char* value)
{
  setMember(doc, key, value);
}

// Helper to set an int field
inline void setJsonField(JsonDocument& doc, const char* key, std::int32_t value)
{
  setMember(doc, key, value);
}

// Helper to set a int64 field
inline void setJsonField(JsonDocument& doc, const char* key, std::int64_t value)
{
  setMember(doc, key, value);
}

// Helper to set a double field
inline void setJsonField(JsonDocument& doc, const char* key, double value)
{
  setMember(doc, key, value);
}

// Helper to set a bool field
inline void setJsonField(JsonDocument& doc, const char* key, bool value)
{
  setMember(doc, key, value);
}

// Helper to set a null field
inline void setJsonFieldNull(JsonDocument& doc, const char* key)
{
  setMember(doc, key, nullptr);
}

// Helper to create an empty JSON object
inline JsonDocument createJsonObject()
{
  return nlohmann::json::object();
}

} // namespace boxpp::test

#endif // BOXPP_USE_RAPIDJSON_ADAPTER
