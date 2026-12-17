#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "storage/BillingStorage.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing::withdrawals
{

// The player's request rows (V2 and legacy), each in its own transaction.

/// A request a limit refused: a WithdrawalRequestedByPlayerFailed row under a new uuid (no money moves),
/// the request as `storedRequest` and the refusal as its response (today's WithdrawalAPI.cpp:736-765).
boxpp::ServiceResult<PaymentTransactionData> recordLimitFailure(const BillingStorage& storage,
                                                                const BillingSettings& settings,
                                                                const billing_api::PlayerId& player,
                                                                const MoneyConfig& moneyConfig,
                                                                std::int64_t amount,
                                                                billing_api::PspId psp,
                                                                const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                                const std::string& storedRequest,
                                                                const std::string& description) noexcept;

/// A request: the WithdrawalRequestedByPlayer row under `uuid`, its WithdrawalRequested posting (the
/// amount from available to pending; the ledger refuses it when the player hasn't the money) and the
/// notice when there is one, in one transaction (today's WithdrawalAPI.cpp:774-798).
boxpp::ServiceResult<PaymentTransactionData> recordRequest(const BillingStorage& storage,
                                                           const BillingSettings& settings,
                                                           const boxpp::Uuid& uuid,
                                                           const billing_api::PlayerId& player,
                                                           const MoneyConfig& moneyConfig,
                                                           std::int64_t amount,
                                                           billing_api::PspId psp,
                                                           const std::optional<billing_api::PlayerPaymentMethodId>& method,
                                                           const std::string& storedRequest,
                                                           const std::optional<BalanceUpdated::Fields>& notice) noexcept;

/// After a committed request, whose hold boxpp delivered with the commit: when the ledger refused it (not
/// enough money) the request is closed already (WithdrawalRequestedByPlayerFailed on its uuid, written by
/// BillingService::onRefused) and the answer is today's for "not enough money" (Internal; today a 500 from
/// BalanceController::withdrawalRequestByPlayer, thrown before any row was written). Nothing when the
/// ledger took it or is unavailable.
std::optional<boxpp::ServiceError> settleRequest(const BillingStorage& storage, const PaymentTransactionData& requested, std::int64_t available) noexcept;

} // namespace billing::withdrawals
