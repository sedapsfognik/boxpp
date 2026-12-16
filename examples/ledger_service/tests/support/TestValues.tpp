#pragma once

#include "ledger/core/ExpectValid.hpp"

#include <boxpp/Fatal.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/model/ModelValidator.hpp>

namespace ledger::test
{

template<class Validator>
boxpp::ModelOf<Validator> request(const std::string& json) noexcept
{
  const typename Validator::CreateResult created = Validator::template create<boxpp::NlohmannJsonReader>(json);
  if (!created.model)
  {
    boxpp::fatal("test request refused: " + created.error.value_or("?") + " in " + json);
  }

  return *created.model;
}

template<class Validator>
bool refused(const std::string& json) noexcept
{
  return !Validator::template create<boxpp::NlohmannJsonReader>(json).model;
}

template<class Validator>
boxpp::ModelOf<Validator> make(const typename boxpp::ModelOf<Validator>::Fields& fields) noexcept
{
  return expectValid(Validator::create(fields), "test model");
}

template<class T>
T strong(const typename T::value_type& raw) noexcept
{
  const boxpp::ValueResult<T> created = T::create(raw);
  if (!created.value)
  {
    boxpp::fatal("test value refused: " + created.error.value_or("?"));
  }

  return *created.value;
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
