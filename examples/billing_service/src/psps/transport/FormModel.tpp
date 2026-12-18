#pragma once

#include <boxpp/adapters/http/PistacheFormDataReader.hpp>

namespace billing
{

template<typename Model, typename Validator>
boxpp::CreateResult<Model> getFormModel(const std::map<std::string, std::string>& fields) noexcept
{
  boxpp::PistacheFormDataReader reader(fields);
  return Validator::read(reader);
}

} // namespace billing
