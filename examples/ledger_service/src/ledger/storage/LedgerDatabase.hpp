#pragma once

#include <string_view>

namespace ledger::pg
{

// The ledger's database as its storage failures name it ("postgres 'ledger': deadlock detected").
inline constexpr std::string_view ledgerDatabase = "postgres 'ledger'";

} // namespace ledger::pg
