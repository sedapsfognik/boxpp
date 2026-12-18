#include "psps/payplace/PayplaceRows.hpp"

#include "billing/events/Events.hpp"
#include "generated/cpp/models/events/BalanceUpdatedValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/payments/Rows.hpp"

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>

namespace billing::psps::payplace
{

billing_api::Cents getCentsOf(std::int64_t cents) noexcept
{
  const std::optional<billing_api::Cents> made = payments::getCents(cents);
  if (!made)
  {
    boxpp::fatal("every int64 is Cents");
  }

  return *made;
}

billing_api::CentsOrZero getZeroOrMore(std::int64_t cents) noexcept
{
  const std::optional<billing_api::CentsOrZero> made = payments::getCentsOrZero(cents < 0 ? 0 : cents);
  if (!made)
  {
    boxpp::fatal("0 or more is CentsOrZero");
  }

  return *made;
}

std::optional<billing_api::PspTxId> getInvoiceId(const std::optional<std::string>& id) noexcept
{
  return id ? payments::getPspTxId(*id) : std::nullopt;
}

std::optional<billing_api::ManagerComment> getComment(const std::optional<std::string>& text) noexcept
{
  if (!text)
  {
    return std::nullopt;
  }

  return billing_api::ManagerComment::create(std::string(boxpp::slice(*text, 0, 4096))).value;
}

boxpp::ServiceResult<PaymentTransactionData>
appendRow(BillingTx& tx, const BillingSettings& settings, const NewPaymentTransactionData::Fields& fields, const payments::LedgerEffect& effect) noexcept
{
  const boxpp::ServiceResult<NewPaymentTransactionData> row = payments::getNewRow(fields);
  if (!row.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(*row.error);
  }

  return payments::record(tx, settings, *row.value, effect);
}

std::optional<boxpp::ServiceError> notifyBalance(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated::Fields& event) noexcept
{
  const boxpp::CreateResult<BalanceUpdated> made = BalanceUpdatedValidator::create(event);
  if (!made.model)
  {
    return internal("a balance notification breaks its model: " + made.error.value_or(""));
  }

  return events::balanceUpdated(tx, settings, *made.model);
}

} // namespace billing::psps::payplace
