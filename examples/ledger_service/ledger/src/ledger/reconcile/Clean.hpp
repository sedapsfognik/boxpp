#pragma once

#include "ReconcileReport.hpp"

namespace ledger
{

// No violations, and the run went through.
bool clean(const ReconcileReport& report) noexcept;

} // namespace ledger
