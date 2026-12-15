#pragma once

#include <memory>

#include <sqlpp11/postgresql/connection.h>

namespace ledger::pg
{

// A borrowed connection: `connection` stays valid while `poolGuard` (the pool's guard) lives.
struct Lease
{
  sqlpp::postgresql::connection* connection = nullptr;
  std::shared_ptr<void> poolGuard;
};

} // namespace ledger::pg
