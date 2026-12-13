#pragma once

#include "JournalTemplateRef.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::chart
{

// Version 1 of a template, the version every template of the chart has.
TemplateVersion version1() noexcept;
JournalTemplateRef v1(JournalTemplate id) noexcept;

} // namespace ledger::chart
