#pragma once

#include <memory>
#include <string>

#include <sqlpp11/postgresql/connection.h>

namespace ledger::test
{

// A connection to a database, or why there is none (the server isn't there).
struct TestConnection
{
  std::unique_ptr<sqlpp::postgresql::connection> connection = nullptr;
  std::string error                                         = {};
};

} // namespace ledger::test
