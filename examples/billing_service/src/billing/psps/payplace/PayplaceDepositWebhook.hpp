#pragma once

#include "generated/cpp/enums/PayplaceService.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/psps/PayplaceInvoice.hpp"

#include <optional>
#include <string>

namespace billing
{
class Billing;
} // namespace billing

namespace billing::psps::payplace
{

/// What POST /payplace/deposit_webhook records once PayplaceIntegration has checked its signature and read the
/// invoice (today's PayplacePp::processDepositWebhook from the uuid lookup on, PayplacePp.cpp:403-826): with the
/// payment its reference_id names locked, the next row of provider `psp` (`service` the one the body named), its
/// balance effect, the player's notification and, for a card or wallet deposit, its fiscal receipt; `rawBody` is
/// stored as the row's response. The ledger posting is delivered after the commit. std::nullopt: answered 200; a
/// failed conversion is answered after its row is committed.
std::optional<BillingFailure> recordDepositCallback(
  billing::Billing& billing, billing_api::PspId psp, billing_api::PayplaceService service, const PayplaceInvoice& invoice, const std::string& rawBody) noexcept;

} // namespace billing::psps::payplace
