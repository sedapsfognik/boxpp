#pragma once

#include <boxpp/adapters/adapter_registry.hpp>
#include <boxpp/adapters/data_writer.hpp>
#include <nlohmann/json.hpp>

namespace boxpp
{

// Usage:
//   nlohmann::json j;
//   NlohmannJsonWriter writer(j);
//   writer.setStringField("name", "John");
//   std::string result = j.dump();  // {"name":"John"}
class NlohmannJsonWriter : public IDataWriter
{
public:
  explicit NlohmannJsonWriter(nlohmann::json& json) noexcept;

  std::string_view getMimeType() const override;
  std::optional<int64_t> commit() override;

  std::optional<std::string> setInt8Field(std::string_view fieldName, int8_t value) override;
  std::optional<std::string> setInt16Field(std::string_view fieldName, int16_t value) override;
  std::optional<std::string> setInt32Field(std::string_view fieldName, int32_t value) override;
  std::optional<std::string> setInt64Field(std::string_view fieldName, int64_t value) override;

  std::optional<std::string> setUInt8Field(std::string_view fieldName, uint8_t value) override;
  std::optional<std::string> setUInt16Field(std::string_view fieldName, uint16_t value) override;
  std::optional<std::string> setUInt32Field(std::string_view fieldName, uint32_t value) override;
  std::optional<std::string> setUInt64Field(std::string_view fieldName, uint64_t value) override;

  std::optional<std::string> setStringField(std::string_view fieldName, const std::string& value) override;

  std::optional<std::string> setBoolField(std::string_view fieldName, bool value) override;

  std::optional<std::string> setF32Field(std::string_view fieldName, float value) override;
  std::optional<std::string> setF64Field(std::string_view fieldName, double value) override;

  std::optional<std::string> setRawJsonField(std::string_view fieldName, const std::string& jsonStr) override;

private:
  nlohmann::json& json_;
};

/// Registers the nlohmann JSON writer for application/json, once, unless the
/// static registrar in nlohmann_writer.cpp already did. That registrar is
/// dropped when a program links boxpp::core statically without referencing the
/// file (a generated client used without the service), so code that writes JSON
/// through the registry calls this first.
inline void ensureNlohmannJsonWriterRegistered()
{
  static const bool done = []()
  {
    try
    {
      AdapterRegistry::instance().registerJsonWriter<nlohmann::json>("application/json",
                                                                     [](nlohmann::json& json)
                                                                     {
                                                                       return std::make_unique<NlohmannJsonWriter>(json);
                                                                     });
    }
    catch (...)
    {
      // Already registered (the static registrar ran): the duplicate throws by design.
    }
    return true;
  }();
  (void)done;
}

template<typename Model>
struct ModelWriterBinding<Model, NlohmannJsonWriter>
{
  static std::string write(const Model& model)
  {
    nlohmann::json json;
    NlohmannJsonWriter writer(json);
    model.write(writer);
    return json.dump();
  }
};

} // namespace boxpp
