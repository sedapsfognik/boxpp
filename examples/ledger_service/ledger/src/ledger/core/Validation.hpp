#pragma once

// The rules of a journal entry no type can state, checked against the catalog before any I/O. What a
// type or a model says (an amount above 0, an idempotency key's length, an actor that isn't empty)
// the generated models already checked when the draft was built.

#include "ledger/core/Catalog.hpp"
#include "ledger/core/Types.hpp"

#include <optional>
#include <string>

namespace ledger
{

// The journal entry against the chart: its template (known, enabled, the reason and the posting
// `service` allowed, actor and comment where it requires them), its links' types (known, no
// duplicate), something to post, and every transfer and account it declares. Returns an error or
// nullopt. `reversal` skips the reason check and reads the flows backwards (a reversal mirrors a
// journal entry that was already validated).
std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, const ServiceName& service, bool reversal = false) noexcept;

// One transfer: two different accounts in one money config, each the shape of its type, on a flow the
// template allows (reversed for a reversal).
std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templ, const TransferLine& transfer, bool reversal = false) noexcept;

// Deterministic hash of the caller-controlled part of a journal entry and the service posting it
// (what makes two requests "the same" for idempotency): 16 lowercase hex digits, stored with the
// journal entry. A planner's output is not part of it (it depends on balances), its input is.
std::string requestHash(const JournalEntrySpec& spec, const ServiceName& service) noexcept;

} // namespace ledger
