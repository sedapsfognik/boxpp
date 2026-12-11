#pragma once

#include "ledger/core/catalog.h"
#include "ledger/core/types.h"

#include <cstdint>
#include <optional>
#include <string>

namespace ledger
{

inline constexpr std::uint64_t kMaxIdempotencyKey = 128;
inline constexpr std::uint64_t kMaxAccountRef     = 64;
inline constexpr std::uint64_t kMaxLinkRef        = 128;
inline constexpr std::uint64_t kMaxGroupRef       = 32;
inline constexpr std::uint64_t kMaxService        = 32;
inline constexpr std::uint64_t kMaxActor          = 64;
inline constexpr std::uint64_t kMaxComment        = 1024;

// Static checks of a spec against the catalog, before any I/O. Returns an error or nullopt.
// `reversal` skips the flow check (a reversal mirrors an entry that was already validated).
std::optional<std::string> validateSpec(const Catalog& catalog, const JournalEntrySpec& spec, bool reversal = false) noexcept;

// Checks one transfer: amount, units, key shapes, template flow.
std::optional<std::string> validateTransfer(const Catalog& catalog, const TemplateDef& templ, const TransferSpec& t, bool reversal = false) noexcept;

// Deterministic hash of the caller-controlled part of a spec (what makes two requests "the same"
// for idempotency). Planner output is not part of it: it depends on balances.
std::string requestHash(const JournalEntrySpec& spec) noexcept;

} // namespace ledger
