#pragma once

#include "JournalTemplateRef.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::chart
{

// Version 1, the version every template of the chart has.
TemplateVersion version1() noexcept;
// Version 1 of the template `id`: the reference the catalog knows it by.
JournalTemplateRef version1Of(JournalTemplate id) noexcept;

} // namespace ledger::chart
