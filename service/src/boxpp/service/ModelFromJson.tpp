#pragma once

#include <string>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/ModelFromJson.hpp>

namespace boxpp
{

template<typename Model, typename Validator>
CreateResult<Model> modelFromJson(const std::string& json) noexcept
{
  return Validator::template create<NlohmannJsonReader>(json);
}

} // namespace boxpp
