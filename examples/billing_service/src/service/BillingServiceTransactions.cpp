#include "billing/accounts/CardMasks.hpp"
#include "billing/accounts/CardValidations.hpp"
#include "billing/accounts/PaymentAccountList.hpp"
#include "billing/transactions/Receipts.hpp"
#include "billing/transactions/TransactionHistory.hpp"
#include "billing/transactions/TransactionReads.hpp"
#include "service/BillingService.hpp"

// A player's payments and what billing keeps about the player's means of payment: a payment at its
// latest status, the history and its CSV report, the fiscal receipt, the card masks, the saved payment
// accounts and GumBallPay's card check (src/billing/transactions/, accounts/).

boxpp::ServiceResult<TransactionView> BillingService::transaction(const boxpp::Uuid& uuid) noexcept
{
  return answered(billing::transactions::transaction(*this, uuid), as404Or503);
}

boxpp::ServiceResult<TransactionPage> BillingService::transactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  return answered(billing::transactions::transactionPage(*this, player, search), as400Or503);
}

boxpp::ServiceResult<TransactionReport> BillingService::formattedTransactions(const billing_api::PlayerId& player, const TransactionSearch& search) noexcept
{
  return answered(billing::transactions::transactionReport(*this, player, search), as400Or503);
}

boxpp::ServiceResult<ReceiptRef> BillingService::receiptId(const boxpp::Uuid& uuid) noexcept
{
  return answered(billing::transactions::receiptId(*this, uuid), as404Or503);
}

boxpp::ServiceResult<void> BillingService::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  return answered(billing::transactions::setReceipt(*this, uuid, receipt), as404Or503);
}

boxpp::ServiceResult<CardMasks> BillingService::cardMasks(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::accounts::cardMasks(*this, player), as503);
}

boxpp::ServiceResult<PaymentAccounts> BillingService::paymentAccounts(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::accounts::paymentAccounts(*this, player), as503);
}

boxpp::ServiceResult<CardValidated> BillingService::validateCard(const billing_api::PlayerId& player, const CardValidation& validation) noexcept
{
  return answered(billing::accounts::validateCard(*this, player, validation), as400Or503);
}
