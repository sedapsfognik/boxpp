#pragma once

#include "generated/cpp/models/core/BillingFailure.hpp"

#include <optional>

#include <boxpp/types/Uuid.hpp>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::fourbill
{

/// What 4bill's deposit webhook does with the uuid it carries, after FourBillIntegration read it from the path
/// (today's processFourBillDepositWebhook,
/// DepositAPI.cpp:1387-1480, and the method's processDepositWebhook, Pix.cpp:375-603, MP.cpp:387-634): the
/// payment's method from its rows (FourBillFactory), its status asked of 4bill (/transaction/find), and the
/// row that status writes, credited when paid: what 4bill says was paid less the link's fee, both in the base
/// currency at today's rate. The row, its ledger posting and the player's notification in one transaction on
/// the locked payment; the posting delivered after the commit. A failure is the answer; a failed conversion
/// is answered after its row is committed, as today.
std::optional<BillingFailure> recordDepositStatus(Billing& billing, const boxpp::Uuid& transactionUuid) noexcept;

} // namespace billing::psps::fourbill
