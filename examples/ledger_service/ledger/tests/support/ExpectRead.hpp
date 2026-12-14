#pragma once

#include "ledger/core/ReadResult.hpp"

namespace ledger::test
{

// A read's value; a failed read fails the test (and gives the type's empty value).
template<class T>
T expectRead(const ReadResult<T>& result) noexcept;

} // namespace ledger::test

#include "support/ExpectRead.tpp"
