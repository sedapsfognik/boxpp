#include <boxpp/model/nested_json.hpp>

// Written with the JSON adapter the build compiles (BOXPP_USE_RAPIDJSON_ADAPTER), like
// everything else in core: the text a generated validator hands to setRawJsonField.
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <boxpp/adapters/json/rapidjson/rapidjson_writer.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#else
#include <boxpp/adapters/json/nlohmann/nlohmann_writer.hpp>
#include <nlohmann/json.hpp>
#endif

namespace boxpp
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER

namespace
{
std::string text(const rapidjson::Value& value) noexcept
{
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  value.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}
} // namespace

WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  rapidjson::Document document;
  RapidJsonWriter writer(document);
  const auto base = write(writer);
  if (base.error)
  {
    return {base.error, std::nullopt, std::nullopt};
  }
  return {std::nullopt, base.id, text(document)};
}

struct JsonArrayText::Elements
{
  rapidjson::Document array{rapidjson::kArrayType};

  void push(rapidjson::Value value) noexcept
  {
    array.PushBack(value, array.GetAllocator());
  }
};

JsonArrayText::JsonArrayText() noexcept : elements_(std::make_unique<Elements>())
{
}

JsonArrayText::~JsonArrayText() = default;

std::optional<std::string> JsonArrayText::addModel(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  rapidjson::Document document;
  RapidJsonWriter writer(document);
  const auto base = write(writer);
  if (base.error)
  {
    return base.error;
  }
  rapidjson::Value element;
  element.CopyFrom(document, elements_->array.GetAllocator());
  elements_->push(std::move(element));
  return std::nullopt;
}

std::string JsonArrayText::str() const noexcept
{
  return text(elements_->array);
}

void JsonArrayText::addBool(const bool value) noexcept
{
  elements_->push(rapidjson::Value(value));
}

void JsonArrayText::addSigned(const std::int64_t value) noexcept
{
  elements_->push(rapidjson::Value(value));
}

void JsonArrayText::addUnsigned(const std::uint64_t value) noexcept
{
  elements_->push(rapidjson::Value(value));
}

void JsonArrayText::addDouble(const double value) noexcept
{
  elements_->push(rapidjson::Value(value));
}

void JsonArrayText::addString(const std::string& value) noexcept
{
  elements_->push(rapidjson::Value(value.data(), static_cast<rapidjson::SizeType>(value.size()), elements_->array.GetAllocator()));
}

#else

namespace
{
// The model written through the nlohmann writer, as a JSON value.
WriteResult<nlohmann::json> writeJsonValue(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  nlohmann::json json;
  NlohmannJsonWriter writer(json);
  const auto base = write(writer);
  if (base.error)
  {
    return {base.error, std::nullopt, std::nullopt};
  }
  return {std::nullopt, base.id, std::move(json)};
}
} // namespace

WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  const auto result = writeJsonValue(write);
  if (result.error)
  {
    return {result.error, std::nullopt, std::nullopt};
  }
  return {std::nullopt, result.id, result.data->dump()};
}

struct JsonArrayText::Elements
{
  nlohmann::json array = nlohmann::json::array();
};

JsonArrayText::JsonArrayText() noexcept : elements_(std::make_unique<Elements>())
{
}

JsonArrayText::~JsonArrayText() = default;

std::optional<std::string> JsonArrayText::addModel(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept
{
  auto result = writeJsonValue(write);
  if (result.error)
  {
    return result.error;
  }
  elements_->array.push_back(std::move(*result.data));
  return std::nullopt;
}

std::string JsonArrayText::str() const noexcept
{
  return elements_->array.dump();
}

void JsonArrayText::addBool(const bool value) noexcept
{
  elements_->array.push_back(value);
}

void JsonArrayText::addSigned(const std::int64_t value) noexcept
{
  elements_->array.push_back(value);
}

void JsonArrayText::addUnsigned(const std::uint64_t value) noexcept
{
  elements_->array.push_back(value);
}

void JsonArrayText::addDouble(const double value) noexcept
{
  elements_->array.push_back(value);
}

void JsonArrayText::addString(const std::string& value) noexcept
{
  elements_->array.push_back(value);
}

#endif

} // namespace boxpp
