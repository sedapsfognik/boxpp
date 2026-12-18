#pragma once

#include "generated/cpp/models/requests/WithdrawalRequest.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// The player's request as the withdrawal's first row keeps it (request_to_psp): the payout
// is built from it alone (today's getWithdrawalParametersV2, WithdrawalAPI.cpp:2530-2565).

/// The request as stored: the WithdrawalRequest's JSON, with the requisites resolved and the player's IP.
/// TODO(billing): today the row keeps the raw body plus "X-Real-Ip" and the resolved "iban" and
/// "card_number" (WithdrawalAPI.cpp:729-734); here it is the request model. requestOfRow() still reads
/// today's form, for the withdrawals migrated in flight.
std::string getStoredRequestJson(const WithdrawalRequest& request) noexcept;

/// The request a WithdrawalRequestedByPlayer row keeps: the model's JSON, or today's form (its keys
/// read as getWithdrawalParametersV2 reads them; money, provider and method from the row). BadRequest
/// WithdrawalInsufficientData when the row keeps none; Internal when it isn't JSON (today a 500).
boxpp::ServiceResult<WithdrawalRequest> requestOfRow(const PaymentTransactionData& original) noexcept;

} // namespace billing::withdrawals
