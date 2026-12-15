#pragma once

#include "billing/core/Failures.hpp"
#include "billing/storage/detail/Columns.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/LedgerCallConversions.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "generated/cpp/enums/OutboxStatusConversions.hpp"
#include "generated/cpp/enums/PaymentMethodStatusConversions.hpp"
#include "generated/cpp/enums/PaymentResolutionConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TaxTypeConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/storage/CountryTaxDataValidator.hpp"
#include "generated/cpp/models/storage/EventOutboxDataValidator.hpp"
#include "generated/cpp/models/storage/KycCardDataValidator.hpp"
#include "generated/cpp/models/storage/LedgerPostingDataValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodDataValidator.hpp"
#include "generated/cpp/models/storage/PspDataValidator.hpp"
#include "generated/cpp/models/storage/PspHintsDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include <boxpp/types/Uuid.hpp>

// `auto` in this file names only sqlpp11's types (a row).

namespace billing::storage
{

template<typename Strong, typename Field>
std::optional<Strong> optionalText(const Field& field)
{
  return field.is_null() ? std::nullopt : strongFromColumn<Strong>(std::string(field.value()));
}

template<typename Strong, typename Field>
std::optional<Strong> optionalText(const Field& field, bool& broken)
{
  if (field.is_null())
  {
    return std::nullopt;
  }
  std::optional<Strong> value = strongFromColumn<Strong>(std::string(field.value()));
  broken                      = broken || !value;
  return value;
}

template<typename Row>
boxpp::Outcome<PaymentTransactionData> paymentTransactionOf(const Row& row)
{
  bool broken = false;
  const std::optional<billing_api::PaymentTransactionRowId> id =
    strongFromColumn<billing_api::PaymentTransactionRowId>(static_cast<std::int64_t>(row.id.value()));
  const boxpp::ValueResult<boxpp::Uuid> uuid               = boxpp::Uuid::create(std::string(row.uuid.value()));
  const std::optional<billing_api::PlayerId> player        = strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::TransactionType> type   = enumFromColumn<billing_api::TransactionType>(row.typeId.value());
  const std::optional<billing_api::MoneyType> moneyType    = enumFromColumn<billing_api::MoneyType>(row.moneyTypeId.value());
  const std::optional<billing_api::Currency> currency      = enumFromColumn<billing_api::Currency>(row.currencyId.value());
  const std::optional<billing_api::Cents> amount           = strongFromColumn<billing_api::Cents>(static_cast<std::int64_t>(row.amount.value()));
  const std::optional<billing_api::CentsOrZero> fee        = strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.fee.value()));
  const std::optional<billing_api::CentsOrZero> countryTax = strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.countryTax.value()));
  const std::optional<billing_api::PspId> psp              = enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::PaymentResolution> resolution =
    row.resolutionId.is_null() ? std::nullopt : enumFromColumn<billing_api::PaymentResolution>(row.resolutionId.value());
  const std::optional<billing_api::PlayerPaymentMethodId> paymentMethod =
    row.playerPaymentMethodId.is_null() ? std::nullopt
                                        : strongFromColumn<billing_api::PlayerPaymentMethodId>(static_cast<std::int64_t>(row.playerPaymentMethodId.value()));
  const std::optional<billing_api::PspTxId> pspTx             = optionalText<billing_api::PspTxId>(row.pspTransactionId, broken);
  const std::optional<billing_api::PspPayload> request        = optionalText<billing_api::PspPayload>(row.requestToPsp, broken);
  const std::optional<billing_api::PspPayload> response       = optionalText<billing_api::PspPayload>(row.pspResponse, broken);
  const std::optional<billing_api::ManagerComment> commentary = optionalText<billing_api::ManagerComment>(row.commentary, broken);
  const std::optional<billing_api::FiscalReceiptId> receipt   = optionalText<billing_api::FiscalReceiptId>(row.fiscalReceiptId, broken);
  if (broken || !id || !uuid.value || !player || !type || !moneyType || !currency || !amount || !fee || !countryTax || !psp ||
      (!row.resolutionId.is_null() && !resolution) || (!row.playerPaymentMethodId.is_null() && !paymentMethod))
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(internal("payment_transaction row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PaymentTransactionData> made = PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
    .id                       = *id,
    .uuid                     = *uuid.value,
    .player_id                = *player,
    .type_id                  = *type,
    .money_type_id            = *moneyType,
    .currency_id              = *currency,
    .amount                   = *amount,
    .fee                      = *fee,
    .country_tax              = *countryTax,
    .resolution_id            = resolution,
    .psp_id                   = *psp,
    .player_payment_method_id = paymentMethod,
    .psp_transaction_id       = pspTx,
    .request_to_psp           = request,
    .psp_response             = response,
    .commentary               = commentary,
    .fiscal_receipt_id        = receipt,
    .created_at               = row.createdAt.value(),
  });
  if (!made.model)
  {
    return boxpp::Outcome<PaymentTransactionData>::fail(internal("payment_transaction row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<PaymentTransactionData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<LedgerPostingData> ledgerPostingOf(const Row& row)
{
  const std::optional<billing_api::OutboxRowId> id      = strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
  const boxpp::ValueResult<boxpp::Uuid> uuid            = boxpp::Uuid::create(std::string(row.transactionUuid.value()));
  const std::optional<billing_api::LedgerCall> call     = boxpp::fromString<billing_api::LedgerCall>(std::string(row.call.value()));
  const std::optional<billing_api::PspPayload> body     = strongFromColumn<billing_api::PspPayload>(std::string(row.body.value()));
  const std::optional<billing_api::OutboxStatus> status = boxpp::fromString<billing_api::OutboxStatus>(std::string(row.status.value()));
  const std::optional<billing_api::Attempts> attempts   = strongFromColumn<billing_api::Attempts>(static_cast<std::uint32_t>(row.attempts.value()));
  const std::optional<billing_api::ErrorText> lastError = optionalText<billing_api::ErrorText>(row.lastError);
  const std::optional<std::chrono::system_clock::time_point> postedAt =
    row.postedAt.is_null() ? std::nullopt : std::optional<std::chrono::system_clock::time_point>(row.postedAt.value());
  if (!id || !uuid.value || !call || !body || !status || !attempts)
  {
    return boxpp::Outcome<LedgerPostingData>::fail(internal("ledger_posting row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<LedgerPostingData> made = LedgerPostingDataValidator::create(LedgerPostingData::Fields{
    .id               = *id,
    .transaction_uuid = *uuid.value,
    .call             = *call,
    .body             = *body,
    .status           = *status,
    .attempts         = *attempts,
    .last_error       = lastError,
    .created_at       = row.createdAt.value(),
    .posted_at        = postedAt,
  });
  if (!made.model)
  {
    return boxpp::Outcome<LedgerPostingData>::fail(internal("ledger_posting row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<LedgerPostingData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<EventOutboxData> eventOutboxOf(const Row& row)
{
  const std::optional<billing_api::OutboxRowId> id      = strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
  const std::optional<billing_api::ExternalRefId> key   = strongFromColumn<billing_api::ExternalRefId>(std::string(row.routingKey.value()));
  const std::optional<billing_api::PspPayload> body     = strongFromColumn<billing_api::PspPayload>(std::string(row.payload.value()));
  const std::optional<billing_api::OutboxStatus> status = boxpp::fromString<billing_api::OutboxStatus>(std::string(row.status.value()));
  const std::optional<billing_api::Attempts> attempts   = strongFromColumn<billing_api::Attempts>(static_cast<std::uint32_t>(row.attempts.value()));
  if (!id || !key || !body || !status || !attempts)
  {
    return boxpp::Outcome<EventOutboxData>::fail(internal("event_outbox row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<EventOutboxData> made = EventOutboxDataValidator::create(EventOutboxData::Fields{
    .id          = *id,
    .routing_key = *key,
    .payload     = *body,
    .status      = *status,
    .attempts    = *attempts,
    .last_error  = optionalText<billing_api::ErrorText>(row.lastError),
    .created_at  = row.createdAt.value(),
  });
  if (!made.model)
  {
    return boxpp::Outcome<EventOutboxData>::fail(internal("event_outbox row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<EventOutboxData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<PspData> pspOf(const Row& row)
{
  const std::optional<billing_api::PspId> id          = enumFromColumn<billing_api::PspId>(row.id.value());
  const std::optional<billing_api::PspName> name      = strongFromColumn<billing_api::PspName>(std::string(row.name.value()));
  const std::optional<billing_api::Currency> currency = enumFromColumn<billing_api::Currency>(row.currencyId.value());
  const std::optional<billing_api::PspFeeRatio> depositRatio =
    row.depositFeeRatio.is_null() ? std::nullopt : strongFromColumn<billing_api::PspFeeRatio>(static_cast<double>(row.depositFeeRatio.value()));
  const std::optional<billing_api::CentsOrZero> depositCents =
    strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.depositFeeCents.value()));
  const std::optional<billing_api::PspFeeRatio> withdrawalRatio =
    row.withdrawalFeeRatio.is_null() ? std::nullopt : strongFromColumn<billing_api::PspFeeRatio>(static_cast<double>(row.withdrawalFeeRatio.value()));
  const std::optional<billing_api::CentsOrZero> withdrawalCents =
    strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.withdrawalFeeCents.value()));
  const std::optional<billing_api::Url> logo = row.logoUrl.is_null() ? std::nullopt : strongFromColumn<billing_api::Url>(std::string(row.logoUrl.value()));
  const std::optional<std::chrono::system_clock::time_point> archived =
    row.archivedAt.is_null() ? std::nullopt : std::optional<std::chrono::system_clock::time_point>(row.archivedAt.value());
  if (!id || !name || !currency || (!row.depositFeeRatio.is_null() && !depositRatio) || !depositCents ||
      (!row.withdrawalFeeRatio.is_null() && !withdrawalRatio) || !withdrawalCents || (!row.logoUrl.is_null() && !logo))
  {
    return boxpp::Outcome<PspData>::fail(internal("psp row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PspData> made = PspDataValidator::create(PspData::Fields{
    .id                    = *id,
    .name                  = *name,
    .currency_id           = *currency,
    .deposit_fee_ratio     = depositRatio,
    .deposit_fee_cents     = *depositCents,
    .withdrawal_fee_ratio  = withdrawalRatio,
    .withdrawal_fee_cents  = *withdrawalCents,
    .logo_url              = logo,
    .exposure_rule_applies = row.exposureRuleApplies.value(),
    .active                = row.active.value(),
    .created_at            = row.createdAt.value(),
    .updated_at            = row.updatedAt.value(),
    .archived_at           = archived,
  });
  if (!made.model)
  {
    return boxpp::Outcome<PspData>::fail(internal("psp row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<PspData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<PspHintsData> pspHintsOf(const Row& row)
{
  const std::optional<billing_api::PspId> psp              = enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::Currency> currency      = enumFromColumn<billing_api::Currency>(row.currencyId.value());
  const std::optional<billing_api::CentsOrZero> minDeposit = strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.minDeposit.value()));
  const std::optional<billing_api::CentsOrZero> maxDeposit = strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.maxDeposit.value()));
  const std::optional<billing_api::CentsOrZero> defaultDeposit =
    strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.defaultDeposit.value()));
  const std::optional<std::vector<billing_api::CentsOrZero>> depositHints = centsArray(std::string(row.depositHints.value()));
  const std::optional<std::vector<billing_api::CentsOrZero>> steps        = centsArray(std::string(row.withdrawalSteps.value()));
  const std::optional<billing_api::CentsOrZero> maxWithdrawal =
    strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.maxWithdrawal.value()));
  const std::optional<billing_api::CentsOrZero> defaultWithdrawal =
    strongFromColumn<billing_api::CentsOrZero>(static_cast<std::int64_t>(row.defaultWithdrawal.value()));
  const std::optional<std::vector<billing_api::CentsOrZero>> withdrawHints = centsArray(std::string(row.withdrawalHints.value()));
  const std::string which = "hints row (" + std::to_string(row.pspId.value()) + ", " + std::to_string(row.currencyId.value()) + ")";
  if (!psp || !currency || !minDeposit || !maxDeposit || !defaultDeposit || !depositHints || !steps || !maxWithdrawal || !defaultWithdrawal || !withdrawHints)
  {
    return boxpp::Outcome<PspHintsData>::fail(internal(which + " breaks its model"));
  }
  const boxpp::CreateResult<PspHintsData> made = PspHintsDataValidator::create(PspHintsData::Fields{
    .psp_id             = *psp,
    .currency_id        = *currency,
    .min_deposit        = *minDeposit,
    .max_deposit        = *maxDeposit,
    .default_deposit    = *defaultDeposit,
    .deposit_hints      = *depositHints,
    .withdrawal_steps   = *steps,
    .max_withdrawal     = *maxWithdrawal,
    .default_withdrawal = *defaultWithdrawal,
    .withdrawal_hints   = *withdrawHints,
  });
  if (!made.model)
  {
    return boxpp::Outcome<PspHintsData>::fail(internal(which + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<PspHintsData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<CountryTaxData> countryTaxOf(const Row& row)
{
  const std::optional<billing_api::CountryId> country = strongFromColumn<billing_api::CountryId>(static_cast<std::uint32_t>(row.countryId.value()));
  const std::optional<billing_api::Currency> currency = enumFromColumn<billing_api::Currency>(row.currencyId.value());
  const std::optional<billing_api::TaxType> type      = enumFromColumn<billing_api::TaxType>(row.taxTypeId.value());
  const std::optional<billing_api::TaxRatio> ratio    = strongFromColumn<billing_api::TaxRatio>(static_cast<double>(row.ratio.value()));
  if (row.countryId.value() < 0 || row.countryId.value() > static_cast<std::int64_t>(UINT32_MAX) || !country || !currency || !type || !ratio)
  {
    return boxpp::Outcome<CountryTaxData>::fail(
      internal("country_tax row (" + std::to_string(row.countryId.value()) + ", " + std::to_string(row.taxTypeId.value()) + ") breaks its model"));
  }
  const boxpp::CreateResult<CountryTaxData> made = CountryTaxDataValidator::create(CountryTaxData::Fields{
    .country_id  = *country,
    .currency_id = *currency,
    .tax_type_id = *type,
    .ratio       = *ratio,
  });
  if (!made.model)
  {
    return boxpp::Outcome<CountryTaxData>::fail(internal("country_tax row: " + made.error.value_or("")));
  }
  return boxpp::Outcome<CountryTaxData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<PlayerPaymentMethodData> paymentMethodOf(const Row& row)
{
  const std::optional<billing_api::PlayerPaymentMethodId> id = strongFromColumn<billing_api::PlayerPaymentMethodId>(static_cast<std::int64_t>(row.id.value()));
  const std::optional<billing_api::PlayerId> player =
    row.playerId.value() < 1 ? std::nullopt : strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::PspId> psp       = enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::PspPayload> data = strongFromColumn<billing_api::PspPayload>(std::string(row.data.value()));
  const std::string accountText                     = std::string(row.paymentAccount.value());
  // Today's column is NOT NULL DEFAULT '': an empty account is no account.
  const std::optional<billing_api::PaymentAccount> account = accountText.empty() ? std::nullopt : strongFromColumn<billing_api::PaymentAccount>(accountText);
  const std::optional<billing_api::PaymentMethodStatus> status = enumFromColumn<billing_api::PaymentMethodStatus>(row.paymentMethodStatusId.value());
  if (!id || !player || !psp || !data || (!accountText.empty() && !account) || !status)
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::fail(internal("player_payment_method row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PlayerPaymentMethodData> made = PlayerPaymentMethodDataValidator::create(PlayerPaymentMethodData::Fields{
    .id                       = *id,
    .player_id                = *player,
    .psp_id                   = *psp,
    .data                     = *data,
    .payment_account          = account,
    .payment_method_status_id = *status,
    .created_at               = row.createdAt.value(),
  });
  if (!made.model)
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::fail(
      internal("player_payment_method row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return boxpp::Outcome<PlayerPaymentMethodData>::of(*made.model);
}

template<typename Row>
boxpp::Outcome<KycCardData> kycCardOf(const Row& row)
{
  const std::string verification                     = std::string(row.verificationId.value());
  const std::optional<billing_api::ExternalRefId> id = strongFromColumn<billing_api::ExternalRefId>(verification);
  const std::optional<billing_api::PlayerId> player =
    row.playerId.value() < 1 ? std::nullopt : strongFromColumn<billing_api::PlayerId>(static_cast<std::uint64_t>(row.playerId.value()));
  const std::optional<billing_api::CardMask> cardMask =
    row.cardMask.is_null() ? std::nullopt : strongFromColumn<billing_api::CardMask>(std::string(row.cardMask.value()));
  const std::optional<billing_api::PaymentAccount> iban =
    row.ibanMask.is_null() ? std::nullopt : strongFromColumn<billing_api::PaymentAccount>(std::string(row.ibanMask.value()));
  if (!id || !player || (!row.cardMask.is_null() && !cardMask) || (!row.ibanMask.is_null() && !iban))
  {
    return boxpp::Outcome<KycCardData>::fail(internal("kyc_aml_card row '" + verification + "' breaks its model"));
  }
  const boxpp::CreateResult<KycCardData> made = KycCardDataValidator::create(KycCardData::Fields{
    .verification_id = *id,
    .player_id       = *player,
    .card_mask       = cardMask,
    .iban_mask       = iban,
    .created_at      = row.createdAt.value(),
  });
  if (!made.model)
  {
    return boxpp::Outcome<KycCardData>::fail(internal("kyc_aml_card row '" + verification + "': " + made.error.value_or("")));
  }
  return boxpp::Outcome<KycCardData>::of(*made.model);
}

template<typename Data, typename Result, typename Read>
boxpp::Outcome<std::vector<Data>> allOf(Result& result, const Read& read)
{
  std::vector<Data> rows;
  for (const auto& row : result)
  {
    boxpp::Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return boxpp::Outcome<std::vector<Data>>::fail(*data.failure);
    }
    rows.push_back(std::move(*data.value));
  }
  return boxpp::Outcome<std::vector<Data>>::of(std::move(rows));
}

template<typename Data, typename Result, typename Read>
boxpp::Outcome<std::optional<Data>> firstOf(Result& result, const Read& read)
{
  for (const auto& row : result)
  {
    boxpp::Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return boxpp::Outcome<std::optional<Data>>::fail(*data.failure);
    }
    return boxpp::Outcome<std::optional<Data>>::of(std::move(*data.value));
  }
  return boxpp::Outcome<std::optional<Data>>::of(std::nullopt);
}

} // namespace billing::storage
