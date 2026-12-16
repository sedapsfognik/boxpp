#include <boxpp/model/JsonArrayText.hpp>

// Written with the JSON adapter the build compiles (BOXPP_USE_RAPIDJSON_ADAPTER), like
// everything else in core: the text a generated validator hands to setRawJsonField.
#ifdef BOXPP_USE_RAPIDJSON_ADAPTER
#include <boxpp/adapters/json/RapidJsonWriter.hpp>
#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#else
#include <boxpp/adapters/json/NlohmannJsonWriter.hpp>
#include <nlohmann/json.hpp>
#endif

namespace boxpp
{

#ifdef BOXPP_USE_RAPIDJSON_ADAPTER

namespace
{

// `value` as JSON text.
std::string jsonText(const rapidjson::Value& value) noexcept
{
  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
  value.Accept(writer);
  return std::string(buffer.GetString(), buffer.GetSize());
}

} // namespace

struct JsonArrayText::Elements
{
  void push(rapidjson::Value value) noexcept
  {
    array.PushBack(value, array.GetAllocator());
  }

  rapidjson::Document array{rapidjson::kArrayType};
};

JsonArrayText::JsonArrayText() noexcept : elements_(std::make_unique<Elements>())
{
}

JsonArrayText::~JsonArrayText() noexcept = default;

std::optional<std::string> JsonArrayText::addModel(const std::function<WriteResult<>(DataWriter&)>& write) noexcept
{
  rapidjson::Document document;
  RapidJsonWriter writer(document);
  const WriteResult<> written = write(writer);
  if (written.error)
  {
    return written.error;
  }

  rapidjson::Value element;
  element.CopyFrom(document, elements_->array.GetAllocator());
  elements_->push(std::move(element));
  return std::nullopt;
}

std::string JsonArrayText::str() const noexcept
{
  return jsonText(elements_->array);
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

struct JsonArrayText::Elements
{
  nlohmann::json array = nlohmann::json::array();
};

JsonArrayText::JsonArrayText() noexcept : elements_(std::make_unique<Elements>())
{
}

JsonArrayText::~JsonArrayText() noexcept = default;

std::optional<std::string> JsonArrayText::addModel(const std::function<WriteResult<>(DataWriter&)>& write) noexcept
{
  nlohmann::json element;
  NlohmannJsonWriter writer(element);
  const WriteResult<> written = write(writer);
  if (written.error)
  {
    return written.error;
  }

  elements_->array.push_back(std::move(element));
  return std::nullopt;
}

std::string JsonArrayText::str() const noexcept
{
  return elements_->array.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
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
