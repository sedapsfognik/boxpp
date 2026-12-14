#include "billing/ledger/LedgerRequests.hpp"

#include "billing/core/ExpectValid.hpp"
#include "billing/core/ModelJson.hpp"
#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalReturnedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalWithheldValidator.hpp"
#include "generated/cpp/models/rmq/DepositApprovedValidator.hpp"
#include "generated/cpp/models/rmq/WithdrawalPaidValidator.hpp"
#include "generated/cpp/models/storage/NewLedgerPostingDataValidator.hpp"

#include <string>

#include <boxpp/Fatal.hpp>

namespace billing::ledger
{

namespace
{

std::optional<Funds> fundsOf(const PaymentTransactionData& row, std::int64_t cents) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(cents).value;
  if (!amount)
  {
    return std::nullopt;
  }
  return expectValid(FundsValidator::create(Funds::Fields{
                       .money_type_id = row.money_type_id(),
                       .currency_id   = row.currency_id(),
                       .amount        = *amount,
                     }),
                     "Funds");
}

std::optional<billing_api::ExternalRefId> refOf(const std::string& text) noexcept
{
  return billing_api::ExternalRefId::create(text).value;
}

std::optional<billing_api::ExternalRefId> pspTxOf(const PaymentTransactionData& row) noexcept
{
  return row.payment_provider_transaction_id() ? refOf(std::string(row.payment_provider_transaction_id()->value())) : std::nullopt;
}

std::optional<billing_api::ExternalRefId> stateRowOf(const PaymentTransactionData& row) noexcept
{
  return refOf(std::to_string(row.id().value()));
}

NewLedgerPostingData postingOf(const PaymentTransactionData& row, billing_api::LedgerCall call, const std::string& body) noexcept
{
  const std::optional<billing_api::ProviderPayload> payload = billing_api::ProviderPayload::create(body).value;
  if (!payload)
  {
    boxpp::fatal("a ledger request doesn't fit a ProviderPayload");
  }
  return expectValid(NewLedgerPostingDataValidator::create(NewLedgerPostingData::Fields{
                       .transaction_uuid = row.uuid(),
                       .call             = call,
                       .body             = *payload,
                     }),
                     "NewLedgerPostingData");
}

} // namespace

std::optional<NewLedgerPostingData> depositApproved(const PaymentTransactionData& row, std::int64_t cents) noexcept
{
  const std::optional<Funds> funds = fundsOf(row, cents);
  if (!funds)
  {
    return std::nullopt;
  }
  const DepositApproved request = expectValid(DepositApprovedValidator::create(DepositApproved::Fields{
                                                .player_id          = row.player_id(),
                                                .funds              = *funds,
                                                .provider           = row.psp_id(),
                                                .transaction_id     = row.uuid(),
                                                .provider_tx_id     = pspTxOf(row),
                                                .state_row_id       = stateRowOf(row),
                                                .house_absorbed_fee = std::nullopt,
                                              }),
                                              "DepositApproved");
  return postingOf(row, billing_api::LedgerCall::DepositApprove, jsonOf<DepositApproved, DepositApprovedValidator>(request));
}

std::optional<NewLedgerPostingData> withdrawalRequested(const PaymentTransactionData& row, std::int64_t totalCents) noexcept
{
  const std::optional<Funds> funds = fundsOf(row, totalCents);
  if (!funds)
  {
    return std::nullopt;
  }
  const WithdrawalRequested request = expectValid(WithdrawalRequestedValidator::create(WithdrawalRequested::Fields{
                                                    .player_id        = row.player_id(),
                                                    .funds            = *funds,
                                                    .provider         = row.psp_id(),
                                                    .transaction_id   = row.uuid(),
                                                    .provider_tx_id   = pspTxOf(row),
                                                    .state_row_id     = stateRowOf(row),
                                                    .bonus_forfeiture = std::nullopt,
                                                  }),
                                                  "WithdrawalRequested");
  return postingOf(row, billing_api::LedgerCall::WithdrawalRequest, jsonOf<WithdrawalRequested, WithdrawalRequestedValidator>(request));
}

std::optional<NewLedgerPostingData>
withdrawalPaid(const PaymentTransactionData& row, std::int64_t totalCents, std::int64_t feeCents, std::int64_t taxCents) noexcept
{
  const std::optional<Funds> funds = fundsOf(row, totalCents);
  if (!funds)
  {
    return std::nullopt;
  }
  // TODO(billing): the tax needs its country (tax_country) in the ledger; today's code keeps it in the
  // pending amount and the payout. Until the country travels with the row, the tax stays in the payout.
  static_cast<void>(taxCents);
  const WithdrawalPaid request = expectValid(WithdrawalPaidValidator::create(WithdrawalPaid::Fields{
                                               .player_id      = row.player_id(),
                                               .funds          = *funds,
                                               .provider       = row.psp_id(),
                                               .transaction_id = row.uuid(),
                                               .provider_tx_id = pspTxOf(row),
                                               .state_row_id   = stateRowOf(row),
                                               .fee_to_house   = fundsOf(row, feeCents),
                                               .tax            = std::nullopt,
                                               .tax_country    = std::nullopt,
                                             }),
                                             "WithdrawalPaid");
  return postingOf(row, billing_api::LedgerCall::WithdrawalPay, jsonOf<WithdrawalPaid, WithdrawalPaidValidator>(request));
}

std::optional<NewLedgerPostingData>
withdrawalReturned(const PaymentTransactionData& row, std::int64_t totalCents, billing_api::UpdateBalanceReason reason) noexcept
{
  const std::optional<Funds> funds = fundsOf(row, totalCents);
  if (!funds)
  {
    return std::nullopt;
  }
  const WithdrawalReturned request = expectValid(WithdrawalReturnedValidator::create(WithdrawalReturned::Fields{
                                                   .player_id      = row.player_id(),
                                                   .funds          = *funds,
                                                   .provider       = row.psp_id(),
                                                   .transaction_id = row.uuid(),
                                                   .provider_tx_id = pspTxOf(row),
                                                   .state_row_id   = stateRowOf(row),
                                                   .reason_id      = reason,
                                                 }),
                                                 "WithdrawalReturned");
  return postingOf(row, billing_api::LedgerCall::WithdrawalReturn, jsonOf<WithdrawalReturned, WithdrawalReturnedValidator>(request));
}

std::optional<NewLedgerPostingData> withdrawalWithheld(const PaymentTransactionData& row, std::int64_t cents, billing_api::UpdateBalanceReason reason) noexcept
{
  const std::optional<Funds> funds = fundsOf(row, cents);
  if (!funds)
  {
    return std::nullopt;
  }
  const WithdrawalWithheld request = expectValid(WithdrawalWithheldValidator::create(WithdrawalWithheld::Fields{
                                                   .player_id      = row.player_id(),
                                                   .funds          = *funds,
                                                   .provider       = row.psp_id(),
                                                   .transaction_id = row.uuid(),
                                                   .provider_tx_id = pspTxOf(row),
                                                   .state_row_id   = stateRowOf(row),
                                                   .reason_id      = reason,
                                                 }),
                                                 "WithdrawalWithheld");
  return postingOf(row, billing_api::LedgerCall::WithdrawalWithhold, jsonOf<WithdrawalWithheld, WithdrawalWithheldValidator>(request));
}

} // namespace billing::ledger
