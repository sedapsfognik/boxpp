#include "billing/providers/payplace/PayplacePreauth.hpp"

#include "billing/app/Billing.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/Failures.hpp"
#include "billing/core/ModelJson.hpp"
#include "billing/payments/Rows.hpp"
#include "billing/providers/payplace/PayplaceAmounts.hpp"
#include "billing/providers/payplace/PayplaceClients.hpp"
#include "billing/providers/payplace/PayplaceCodes.hpp"
#include "billing/providers/payplace/PayplaceMatches.hpp"
#include "billing/providers/payplace/PayplaceRows.hpp"
#include "billing/storage/PaymentMethods.hpp"
#include "billing/storage/PaymentRows.hpp"
#include "generated/cpp/clients/PayplaceApiApiClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PayplaceTrxTypeConversions.hpp"
#include "generated/cpp/models/providers/PayplaceInvoicePathValidator.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceRefDataValidator.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceRefValidator.hpp"
#include "generated/cpp/models/providers/PayplaceInvoiceValidator.hpp"

#include <chrono>
#include <string>
#include <vector>

#include <boxpp/EnumConversions.hpp>
#include <spdlog/spdlog.h>

namespace billing::providers::payplace
{

namespace
{

std::string joined(const std::vector<std::string>& ids) noexcept
{
  std::string text;
  for (const std::string& id : ids)
  {
    text += (text.empty() ? "" : ", ") + id;
  }
  return text;
}

/// The hold's amount in the base currency: std::nullopt (logged) when it can't be read or converted.
std::optional<std::int64_t>
baseCentsOf(billing::Billing& billing, const std::optional<std::int64_t>& cents, const PayplaceInvoiceAttributes& attributes, const std::string& uuid) noexcept
{
  const std::optional<billing_api::Currency> currency = boxpp::fromString<billing_api::Currency>(attributes.currency().value_or(""));
  if (!cents || !currency)
  {
    spdlog::error("[payplace] preauth check: currency conversion failed for uuid: {}: unknown amount or currency", uuid);
    return std::nullopt;
  }
  const Outcome<std::int64_t> base = billing.exchange().toBase(*cents, *currency);
  if (!base.ok())
  {
    spdlog::error("[payplace] preauth check: currency conversion failed for uuid: {}: {}", uuid, base.failure->description());
    return std::nullopt;
  }
  return *base.value;
}

/// Capture (`capture` true) or void the hold (authorizeDepositTransaction, PayplacePp.cpp:1676-1729): no amount, the
/// whole hold. False (logged) when Payplace refused or didn't answer.
bool settleHold(billing_api::PayplaceApiApiClient& client, const PayplaceInvoicePath& path, bool capture, const std::string& uuid) noexcept
{
  const PayplaceInvoiceRef reference    = expectValid(PayplaceInvoiceRefValidator::create(PayplaceInvoiceRef::Fields{
                                                        .data = expectValid(PayplaceInvoiceRefDataValidator::create(PayplaceInvoiceRefData::Fields{
                                                                              .id   = path.id(),
                                                                              .type = billing_api::toStringStd(billing_api::PayplaceTrxType::PaymentInvoices),
                                                                         }),
                                                                         "PayplaceInvoiceRefData"),
                                                   }),
                                                   "PayplaceInvoiceRef");
  const boxpp::ClientVoidResult settled = capture ? client.capturePaymentInvoice(reference, path) : client.voidPaymentInvoice(reference, path);
  if (!settled.ok())
  {
    spdlog::error("[payplace] preauth check: {} failed for uuid: {}: {}", capture ? "capture" : "void", uuid, settled.error.value_or(""));
    return false;
  }
  return true;
}

/// Appends the hold's row with the payment locked, and tells the player. Nothing when the deposit moved on meanwhile.
/// TODO(billing): review — changed from today: today the row is appended whatever came between the GET and the write,
/// so a processed callback handled between the capture and this row leaves Authorized after Approved and lets a
/// duplicate processed credit again (bug B8). The lock alone doesn't prevent it (the capture happens before the
/// write); this re-check of the locked latest row does. Today: PayplaceCardPp.cpp:184-205, PayplacePp.cpp:426-438.
std::optional<PaymentTransactionData> appendHoldRow(billing::Billing& billing,
                                                    const PaymentTransactionData& pending,
                                                    billing_api::TransactionType type,
                                                    billing_api::UpdateBalanceReason reason,
                                                    std::int64_t baseCents,
                                                    std::int64_t feeCents,
                                                    const std::string& answer) noexcept
{
  const std::string uuid                        = std::string(pending.uuid().value());
  const Outcome<PaymentTransactionData> written = billing.storage().write<PaymentTransactionData>(
    [&](BillingTx& tx) -> Outcome<PaymentTransactionData>
    {
      const Outcome<std::optional<PaymentTransactionData>> latest = storage::latestRowLocked(tx, pending.uuid());
      if (!latest.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*latest.failure);
      }
      if (!*latest.value || (*latest.value)->type_id() != billing_api::TransactionType::DepositWebhookAuthPending)
      {
        return Outcome<PaymentTransactionData>::fail(badRequest("the deposit is no longer waiting for its hold"));
      }
      NewPaymentTransactionData::Fields fields = payments::nextRowFields(**latest.value, type);
      fields.money_type_id                     = billing_api::MoneyType::RealMoney;
      fields.currency_id                       = billing.exchange().baseCurrency();
      fields.amount                            = centsOf(baseCents);
      // TODO(billing): Payplace's fee is in UAH and is stored in the base currency's config (bug B23); kept.
      fields.fee                                = zeroOrMore(feeCents);
      fields.country_tax                        = zeroOrMore(0);
      fields.psp_id                             = pending.psp_id();
      fields.player_payment_method_id           = std::nullopt;
      fields.payment_provider_transaction_id    = pending.payment_provider_transaction_id();
      fields.payment_provider_response          = payments::payload(answer);
      const Outcome<PaymentTransactionData> row = appendRow(tx, billing.settings(), fields, payments::LedgerEffect{});
      if (!row.ok())
      {
        return row;
      }
      if (const std::optional<Failure> notNotified = notifyBalance(tx,
                                                                   billing.settings(),
                                                                   BalanceUpdated::Fields{
                                                                     .player_id        = pending.player_id(),
                                                                     .reason           = reason,
                                                                     .transaction_uuid = pending.uuid(),
                                                                     .psp_id           = pending.psp_id(),
                                                                     .bonuses_updated  = false,
                                                                   }))
      {
        return Outcome<PaymentTransactionData>::fail(*notNotified);
      }
      return row;
    });
  if (!written.ok())
  {
    spdlog::error("[payplace] preauth check: no row for uuid: {}: {}", uuid, written.failure->description());
    return std::nullopt;
  }
  return *written.value;
}

/// One pending deposit (PayplaceCardPp.cpp:99-266): the row it got, or nothing.
std::optional<PaymentTransactionData>
checkHold(billing::Billing& billing, billing_api::PayplaceApiApiClient& client, const PaymentTransactionData& pending) noexcept
{
  const std::string uuid = std::string(pending.uuid().value());
  if (!pending.payment_provider_transaction_id())
  {
    spdlog::warn("[payplace] preauth check: empty externalId for uuid: {}", uuid);
    return std::nullopt;
  }
  const std::string externalId                        = std::string(pending.payment_provider_transaction_id()->value());
  const boxpp::CreateResult<PayplaceInvoicePath> path = PayplaceInvoicePathValidator::create(PayplaceInvoicePath::Fields{.id = externalId});
  if (!path.model)
  {
    spdlog::warn("[payplace] preauth check: unusable externalId for uuid: {}", uuid);
    return std::nullopt;
  }
  const boxpp::ClientResult<PayplaceInvoice> found = client.getPaymentInvoice(*path.model);
  if (!found.ok() || !found.data)
  {
    spdlog::error("[payplace] preauth check: error for uuid: {}: {}", uuid, found.error.value_or("no answer"));
    return std::nullopt;
  }
  if (!found.data->data().attributes())
  {
    spdlog::warn("[payplace] preauth check: invalid response structure for uuid: {}", uuid);
    return std::nullopt;
  }
  const PayplaceInvoiceAttributes& attributes = *found.data->data().attributes();
  // TODO(billing): today the GET's body is stored as received; the client gives its model (TODO(boxpp): a client's raw
  // answer body), which keeps what a PRM's approval reads back (rrn, approval_code).
  const std::string answer                    = jsonOf<PayplaceInvoice, PayplaceInvoiceValidator>(*found.data);
  const billing_api::PayplaceTrxStatus status = statusOf(attributes.status());

  if (status == billing_api::PayplaceTrxStatus::Authorized)
  {
    const Outcome<std::vector<KycCardData>> cards = billing.storage().read<std::vector<KycCardData>>(
      [&](BillingTx& tx) -> Outcome<std::vector<KycCardData>>
      {
        return storage::kycCards(tx, pending.player_id());
      });
    if (!cards.ok())
    {
      spdlog::error("[payplace] preauth check: error for uuid: {}: {}", uuid, cards.failure->description());
      return std::nullopt;
    }
    const PayplaceMatch match                   = cardMatch(attributes, *cards.value);
    const bool checksOk                         = !match.held_as();
    const std::optional<std::int64_t> baseCents = baseCentsOf(billing, paidCents(attributes), attributes, uuid);
    if (!baseCents)
    {
      // Voided, and no row: the deposit stays pending, and the next run's GET says voided, a decline (PayplaceCardPp.cpp:159-179).
      settleHold(client, *path.model, false, uuid);
      return std::nullopt;
    }
    const std::optional<std::int64_t> fee = feeCents(attributes);
    if (!settleHold(client, *path.model, checksOk, uuid))
    {
      return std::nullopt;
    }
    return appendHoldRow(billing,
                         pending,
                         checksOk ? billing_api::TransactionType::DepositWebhookAuthorized : billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard,
                         checksOk ? billing_api::UpdateBalanceReason::DepositWebhookAuthorized
                                  : billing_api::UpdateBalanceReason::DepositRefundedByPrmNonVerifiedCard,
                         *baseCents,
                         fee.value_or(0),
                         answer);
  }
  if (status == billing_api::PayplaceTrxStatus::Voided || status == billing_api::PayplaceTrxStatus::AuthorizeFailed)
  {
    const std::optional<std::int64_t> baseCents = baseCentsOf(billing, invoiceCents(attributes), attributes, uuid);
    if (!baseCents)
    {
      return std::nullopt;
    }
    return appendHoldRow(billing,
                         pending,
                         billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider,
                         billing_api::UpdateBalanceReason::DepositDeclineByPp,
                         *baseCents,
                         0,
                         answer);
  }
  // TODO(billing): any other status (created, authorize_pending, processed, expired, …) is polled again every run,
  // forever, one GET each, one after another (bug B15); kept. Today: PayplaceCardPp.cpp:255-256.
  return std::nullopt;
}

} // namespace

std::optional<Failure> runPreauth(billing::Billing& billing) noexcept
{
  const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
  const std::optional<PayplaceSettings>& settings     = billing.settings().providers().payplace();
  if (!settings)
  {
    return std::nullopt;
  }
  // Card payin credentials for every hold, Apple/Google Pay's too (PayplaceCardPp.cpp:48).
  const std::shared_ptr<billing_api::PayplaceApiApiClient> client = clientFor(billing.transport(), *settings, settings->card().payin());

  // Every payment whose latest row is DepositWebhookAuthPending, of PayplaceCard or PayplaceAppleGooglePay
  // (PayplaceCardPp.cpp:54-84). NOTE (today): only card deposits wait for a hold (payplace.md N3).
  const Outcome<std::vector<PaymentTransactionData>> latest = billing.storage().read<std::vector<PaymentTransactionData>>(
    [](BillingTx& tx) -> Outcome<std::vector<PaymentTransactionData>>
    {
      return storage::latestRowsWithTypes(tx, std::vector<billing_api::TransactionType>{billing_api::TransactionType::DepositWebhookAuthPending});
    });
  if (!latest.ok())
  {
    return latest.failure;
  }
  std::vector<PaymentTransactionData> pending;
  std::vector<std::string> externalIds;
  for (const PaymentTransactionData& row : *latest.value)
  {
    if (row.psp_id() == billing_api::PspId::PayplaceCard || row.psp_id() == billing_api::PspId::PayplaceAppleGooglePay)
    {
      pending.push_back(row);
      externalIds.push_back(row.payment_provider_transaction_id() ? std::string(row.payment_provider_transaction_id()->value()) : std::string());
    }
  }
  if (pending.empty())
  {
    return std::nullopt;
  }
  spdlog::info("[payplace] preauth check: found {} pending transaction(s), externalIds: [{}]", pending.size(), joined(externalIds));

  std::vector<std::string> captured;
  std::vector<std::string> voided;
  std::vector<std::string> declined;
  for (const PaymentTransactionData& hold : pending)
  {
    const std::optional<PaymentTransactionData> written = checkHold(billing, *client, hold);
    if (!written)
    {
      continue;
    }
    const std::string externalId = hold.payment_provider_transaction_id() ? std::string(hold.payment_provider_transaction_id()->value()) : std::string();
    if (written->type_id() == billing_api::TransactionType::DepositWebhookAuthorized)
    {
      captured.push_back(externalId);
    }
    else if (written->type_id() == billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard)
    {
      voided.push_back(externalId);
    }
    else
    {
      declined.push_back(externalId);
    }
  }
  const std::int64_t elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
  spdlog::info("[payplace] preauth check: processed {} deposit(s) in {}ms | captured: {} [{}] | voided (mismatch): {} [{}] | declined by PP: {} [{}]",
               pending.size(),
               elapsedMs,
               captured.size(),
               joined(captured),
               voided.size(),
               joined(voided),
               declined.size(),
               joined(declined));
  return std::nullopt;
}

} // namespace billing::providers::payplace
