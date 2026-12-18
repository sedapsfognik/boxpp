#pragma once

#include <boxpp/Fatal.hpp>
#include <boxpp/service/ModelFromJson.hpp>
#include <boxpp/service/ModelSerialization.hpp>

namespace billing
{

template<typename Model, typename Validator>
std::string getJson(const Model& model) noexcept
{
  const boxpp::WriteResult<std::string> written = boxpp::serializeModel<Model, Validator>(model, "application/json");
  if (!written.data)
  {
    boxpp::fatal("a valid model didn't write as JSON: " + written.error.value_or(""));
  }

  return *written.data;
}

template<typename Model, typename Validator>
boxpp::CreateResult<Model> getModelOfJson(const std::string& json) noexcept
{
  return boxpp::modelFromJson<Model, Validator>(json);
}

} // namespace billing
