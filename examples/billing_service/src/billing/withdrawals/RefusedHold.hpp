#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/boxpp/Delivery.hpp"
#include "generated/cpp/boxpp/OutboxCallData.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

/// A withdrawal hold the ledger refused (the at-least-once WithdrawalRequest posting, refused right after
/// the request committed or later by boxpp's retry job): the withdrawal is closed with
/// WithdrawalRequestedByPlayerFailed, the ledger's reason as its response, so it doesn't wait for approval
/// with nothing held. Any other refused call is left as it is (boxpp logs it: a bug or a race to look at).
/// Runs in the transaction that records the refusal (BillingService::onRefused).
std::optional<boxpp::ServiceError>
closeRefusedHold(BillingTx& tx, const BillingSettings& settings, const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal) noexcept;

} // namespace billing::withdrawals
