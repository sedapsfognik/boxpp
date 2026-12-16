#pragma once

#include <string>

#include <boxpp/Fatal.hpp>

namespace ledger
{

template<class Model>
Model expectValid(const boxpp::CreateResult<Model>& created, const std::string_view what) noexcept
{
  if (!created.model)
  {
    boxpp::fatal(std::string(what) + ": " + created.error.value_or("invalid"));
  }

  return *created.model;
}

template<class T>
T expectValid(const boxpp::ValueResult<T>& created, const std::string_view what) noexcept
{
  if (!created.value)
  {
    boxpp::fatal(std::string(what) + ": " + created.error.value_or("invalid"));
  }

  return *created.value;
}

} // namespace ledger
