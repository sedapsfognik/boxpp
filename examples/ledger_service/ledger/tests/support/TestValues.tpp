#pragma once

#include "ledger/core/ExpectValid.hpp"

#include <boxpp/Fatal.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>

namespace ledger::test
{

template<class Validator>
ModelOf<Validator> request(const std::string& json) noexcept
{
  const auto made = Validator::template create<boxpp::NlohmannJsonReader>(json);
  if (!made.model)
  {
    boxpp::fatal("test request refused: " + made.error.value_or("?") + " in " + json);
  }
  return *made.model;
}

template<class Validator>
bool refused(const std::string& json) noexcept
{
  return !Validator::template create<boxpp::NlohmannJsonReader>(json).model;
}

template<class Validator>
ModelOf<Validator> make(const typename ModelOf<Validator>::Fields& fields) noexcept
{
  return expectValid(Validator::create(fields), "test model");
}

template<class T>
T strong(const typename T::value_type& raw) noexcept
{
  const auto made = T::create(raw);
  if (!made.value)
  {
    boxpp::fatal("test value refused: " + made.error.value_or("?"));
  }
  return *made.value;
}

template<class T>
T must(const Result<T>& result) noexcept
{
  if (!result.value)
  {
    boxpp::fatal("test value refused: " + result.error);
  }
  return *result.value;
}

} // namespace ledger::test
