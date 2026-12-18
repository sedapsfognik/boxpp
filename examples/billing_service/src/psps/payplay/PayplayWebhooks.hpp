#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/psps/PayplayDepositTransaction.hpp"
#include "generated/cpp/models/psps/PayplayWithdrawalTransaction.hpp"

#include <optional>

#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>
#include <nlohmann/json.hpp>

class BillingService;

namespace billing::psps::payplay
{

// What Payplay's callbacks record (today's PayplayPp::process{Deposit,Withdrawal}Webhook), once
// PayplayIntegration has checked the signature and read the body (JSON {"transaction": {…}, "event_type": …},
// parsed with its keys in the order received). Each records one row in one transaction, the payment locked,
// and delivers its ledger posting after the commit. std::nullopt: answered 200; a boxpp::ServiceError after a
// committed row is answered as today's 500.

/// The body's `transaction` (which must be there) as a top-up's fields.
boxpp::ServiceResult<PayplayDepositTransaction> getDepositTransaction(const nlohmann::ordered_json& body) noexcept;

/// The body's `transaction` (which must be there) as a payout's fields.
boxpp::ServiceResult<PayplayWithdrawalTransaction> getWithdrawalTransaction(const nlohmann::ordered_json& body) noexcept;

/// The deposit `uuid`'s next row for the top-up `transaction`; `body` is stored as the row's response.
std::optional<boxpp::ServiceError> recordDepositCallback(BillingService& billing,
                                                         const boxpp::Uuid& uuid,
                                                         const PayplayDepositTransaction& transaction,
                                                         const nlohmann::ordered_json& body) noexcept;

/// The withdrawal `uuid`'s next row for the payout `transaction`; `body` is stored as the row's response.
std::optional<boxpp::ServiceError> recordPayoutCallback(BillingService& billing,
                                                        const boxpp::Uuid& uuid,
                                                        const PayplayWithdrawalTransaction& transaction,
                                                        const nlohmann::ordered_json& body) noexcept;

} // namespace billing::psps::payplay
