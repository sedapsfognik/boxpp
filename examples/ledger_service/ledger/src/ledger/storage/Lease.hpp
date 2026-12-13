#pragma once

#include <memory>

#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// A borrowed connection: `conn` stays valid while `hold` (the pool's guard) lives.
struct Lease
{
  sqlpp::postgresql::connection* conn = nullptr;
  std::shared_ptr<void> hold;
};

} // namespace ledger::pg
