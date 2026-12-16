#pragma once

#include <string>

#include <gtest/gtest.h>

namespace ledger::test
{

template<class T>
T expectRead(const boxpp::StorageResult<T>& result) noexcept
{
  EXPECT_TRUE(result.ok()) << (result.failure ? result.failure->message() : std::string("no value"));
  return result.value.value_or(T{});
}

template<class T>
T expectRead(const boxpp::StorageResult<T>& result, const T& fallback) noexcept
{
  EXPECT_TRUE(result.ok()) << (result.failure ? result.failure->message() : std::string("no value"));
  return result.value.value_or(fallback);
}

} // namespace ledger::test
