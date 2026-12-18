#include "billing/ledger/LedgerRequests.hpp"

#include "generated/cpp/models/FundsValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalRequestedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalReturnedValidator.hpp"
#include "generated/cpp/models/requests/WithdrawalWithheldValidator.hpp"
#include "generated/cpp/models/rmq/DepositApprovedValidator.hpp"
#include "generated/cpp/models/rmq/WithdrawalPaidValidator.hpp"
#include "logic/core/ExpectValid.hpp"
#include "storage/BillingTx.hpp"

#include <string>
#include <vector>

namespace billing::ledger
{

namespace
{

std::optional<Funds> getFunds(const PaymentTransactionData& row, std::int64_t cents) noexcept
{
  const std::optional<billing_api::PositiveCents> amount = billing_api::PositiveCents::create(cents).value;
  if (!amount)
  {
    return std::nullopt;
  }

  return expectValid(FundsValidator::create({
                       .money_type_id = row.money_type_id(),
                       .currency_id   = row.currency_id(),
                       .amount        = *amount,
                     }),
                     "Funds");
}

std::optional<billing_api::ExternalRefId> getRef(const std::string& text) noexcept
{
  return billing_api::ExternalRefId::create(text).value;
}

std::optional<billing_api::ExternalRefId> getPspTx(const PaymentTransactionData& row) noexcept
{
  return row.psp_transaction_id() ? getRef(std::string(row.psp_transaction_id()->value())) : std::nullopt;
}

std::optional<billing_api::ExternalRefId> getStateRow(const PaymentTransactionData& row) noexcept
{
  return getRef(std::to_string(row.id().value()));
}

} // namespace

LedgerPosting depositApproved(const PaymentTransactionData& row, std::int64_t cents) noexcept
{
  const std::optional<Funds> funds = getFunds(row, cents);
  if (!funds)
  {
    return LedgerPosting{};
  }

  const DepositApproved request = expectValid(DepositApprovedValidator::create({
                                                .player_id          = row.player_id(),
                                                .funds              = *funds,
                                                .provider           = row.psp_id(),
                                                .transaction_id     = row.uuid(),
                                                .provider_tx_id     = getPspTx(row),
                                                .state_row_id       = getStateRow(row),
                                                .house_absorbed_fee = std::nullopt,
                                              }),
                                              "DepositApproved");

  return [request, payment = row.uuid()](BillingTx& tx)
  {
    return tx.getLedgerAtLeastOnce(payment).httpAdminPostDepositApprove(std::vector<DepositApproved::Fields>{request.fields()});
  };
}

LedgerPosting withdrawalRequested(const PaymentTransactionData& row, std::int64_t totalCents) noexcept
{
  const std::optional<Funds> funds = getFunds(row, totalCents);
  if (!funds)
  {
    return LedgerPosting{};
  }

  const WithdrawalRequested request = expectValid(WithdrawalRequestedValidator::create({
                                                    .player_id        = row.player_id(),
                                                    .funds            = *funds,
                                                    .provider         = row.psp_id(),
                                                    .transaction_id   = row.uuid(),
                                                    .provider_tx_id   = getPspTx(row),
                                                    .state_row_id     = getStateRow(row),
                                                    .bonus_forfeiture = std::nullopt,
                                                  }),
                                                  "WithdrawalRequested");

  return [request, payment = row.uuid()](BillingTx& tx)
  {
    return tx.getLedgerAtLeastOnce(payment).httpAdminPostWithdrawalRequest(std::vector<WithdrawalRequested::Fields>{request.fields()});
  };
}

LedgerPosting withdrawalPaid(const PaymentTransactionData& row, std::int64_t totalCents, std::int64_t feeCents, std::int64_t taxCents) noexcept
{
  const std::optional<Funds> funds = getFunds(row, totalCents);
  if (!funds)
  {
    return LedgerPosting{};
  }

  // TODO(billing): the tax needs its country (tax_country) in the ledger; today's code keeps it in the
  // pending amount and the payout. Until the country travels with the row, the tax stays in the payout.
  static_cast<void>(taxCents);

  const WithdrawalPaid request = expectValid(WithdrawalPaidValidator::create({
                                               .player_id      = row.player_id(),
                                               .funds          = *funds,
                                               .provider       = row.psp_id(),
                                               .transaction_id = row.uuid(),
                                               .provider_tx_id = getPspTx(row),
                                               .state_row_id   = getStateRow(row),
                                               .fee_to_house   = getFunds(row, feeCents),
                                               .tax            = std::nullopt,
                                               .tax_country    = std::nullopt,
                                             }),
                                             "WithdrawalPaid");

  return [request, payment = row.uuid()](BillingTx& tx)
  {
    return tx.getLedgerAtLeastOnce(payment).httpAdminPostWithdrawalPay(std::vector<WithdrawalPaid::Fields>{request.fields()});
  };
}

LedgerPosting withdrawalReturned(const PaymentTransactionData& row, std::int64_t totalCents, billing_api::UpdateBalanceReason reason) noexcept
{
  const std::optional<Funds> funds = getFunds(row, totalCents);
  if (!funds)
  {
    return LedgerPosting{};
  }

  const WithdrawalReturned request = expectValid(WithdrawalReturnedValidator::create({
                                                   .player_id      = row.player_id(),
                                                   .funds          = *funds,
                                                   .provider       = row.psp_id(),
                                                   .transaction_id = row.uuid(),
                                                   .provider_tx_id = getPspTx(row),
                                                   .state_row_id   = getStateRow(row),
                                                   .reason_id      = reason,
                                                 }),
                                                 "WithdrawalReturned");

  return [request, payment = row.uuid()](BillingTx& tx)
  {
    return tx.getLedgerAtLeastOnce(payment).httpAdminPostWithdrawalReturn(std::vector<WithdrawalReturned::Fields>{request.fields()});
  };
}

LedgerPosting getWithdrawalWithheld(const PaymentTransactionData& row, std::int64_t cents, billing_api::UpdateBalanceReason reason) noexcept
{
  const std::optional<Funds> funds = getFunds(row, cents);
  if (!funds)
  {
    return LedgerPosting{};
  }

  const WithdrawalWithheld request = expectValid(WithdrawalWithheldValidator::create({
                                                   .player_id      = row.player_id(),
                                                   .funds          = *funds,
                                                   .provider       = row.psp_id(),
                                                   .transaction_id = row.uuid(),
                                                   .provider_tx_id = getPspTx(row),
                                                   .state_row_id   = getStateRow(row),
                                                   .reason_id      = reason,
                                                 }),
                                                 "WithdrawalWithheld");

  return [request, payment = row.uuid()](BillingTx& tx)
  {
    return tx.getLedgerAtLeastOnce(payment).httpAdminPostWithdrawalWithhold(std::vector<WithdrawalWithheld::Fields>{request.fields()});
  };
}

} // namespace billing::ledger
