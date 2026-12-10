#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/model/nested_json.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

namespace
{
// The model written through the writer registered for application/json (the
// nlohmann writer), as a JSON value.
WriteResult<nlohmann::json> writeJsonValue(const std::function<WriteResult<>(IDataWriter&)>& write)
{
  nlohmann::json json;
  const auto writer = AdapterRegistry::instance().createWriter("application/json", json);
  if (!writer)
  {
    return {std::string("No writer registered for MIME type: application/json"), std::nullopt, std::nullopt};
  }
  const auto base = write(*writer);
  if (base.error)
  {
    return {base.error, std::nullopt, std::nullopt};
  }
  return {std::nullopt, base.id, std::move(json)};
}
} // namespace

WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(IDataWriter&)>& write)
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

JsonArrayText::JsonArrayText() : elements_(std::make_unique<Elements>())
{
}

JsonArrayText::~JsonArrayText() = default;

std::optional<std::string> JsonArrayText::addModel(const std::function<WriteResult<>(IDataWriter&)>& write)
{
  auto result = writeJsonValue(write);
  if (result.error)
  {
    return result.error;
  }
  elements_->array.push_back(std::move(*result.data));
  return std::nullopt;
}

std::string JsonArrayText::str() const
{
  return elements_->array.dump();
}

void JsonArrayText::addBool(const bool value)
{
  elements_->array.push_back(value);
}

void JsonArrayText::addSigned(const std::int64_t value)
{
  elements_->array.push_back(value);
}

void JsonArrayText::addUnsigned(const std::uint64_t value)
{
  elements_->array.push_back(value);
}

void JsonArrayText::addDouble(const double value)
{
  elements_->array.push_back(value);
}

void JsonArrayText::addString(const std::string& value)
{
  elements_->array.push_back(value);
}

} // namespace boxpp
