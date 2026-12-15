#pragma once

#include "ReconcileReport.hpp"

namespace ledger
{

// No violations, and the run went through.
bool isClean(const ReconcileReport& report) noexcept;

} // namespace ledger
