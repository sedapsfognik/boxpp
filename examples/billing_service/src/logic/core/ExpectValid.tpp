#pragma once

#include <string>

#include <boxpp/Fatal.hpp>

namespace billing
{

template<typename Model>
Model expectValid(const boxpp::CreateResult<Model>& made, std::string_view what) noexcept
{
  if (!made.model)
  {
    boxpp::fatal(std::string(what) + " refused valid parts: " + made.error.value_or(""));
  }

  return *made.model;
}

} // namespace billing
