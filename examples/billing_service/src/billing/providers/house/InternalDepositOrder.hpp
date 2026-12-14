#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <string>

#include <boxpp/types/Uuid.hpp>

namespace billing::providers::house
{

// The order of an Internal deposit's statuses (today's InternalPp::isTrueDepositStatusOrder,
// InternalPp.cpp:346-359).

/// Whether `next` may follow `previous`: Requested always; LinkGenerated only after Requested; Approved
/// only after LinkGenerated; nothing else.
bool depositOrderAllowed(billing_api::TransactionType previous, billing_api::TransactionType next) noexcept;

/// Today's refusal text: "incorrect transaction order from <previous> to <next>: <uuid>".
std::string depositOrderRefusal(billing_api::TransactionType previous, billing_api::TransactionType next, const boxpp::Uuid& uuid) noexcept;

} // namespace billing::providers::house
