#include "billing/storage/PaymentRows.hpp"

// Generated at build time from db/billing/schema.sql: db::billing::PaymentTransaction, …
#include "billing/core/Failures.hpp"
#include "billing/storage/Columns.hpp"
#include "billing/storage/Run.hpp"
#include "db/billing.h"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "generated/cpp/enums/PaymentResolutionConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"

#include <string>
#include <utility>

#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

// `auto` in this file names only sqlpp11's types (a statement, a result, a row).

namespace billing::storage
{

namespace
{

// A text column that may be NULL, as an optional strong type (NULL, or a value the type refuses:
// see `broken`).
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

// A stored row as its model, or why it breaks the model (a bug or a write around billing).
template<typename Row>
Outcome<PaymentTransactionData> dataOf(const Row& row)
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
  const std::optional<billing_api::PspId> provider         = enumFromColumn<billing_api::PspId>(row.pspId.value());
  const std::optional<billing_api::PaymentResolution> resolution =
    row.resolutionId.is_null() ? std::nullopt : enumFromColumn<billing_api::PaymentResolution>(row.resolutionId.value());
  const std::optional<billing_api::PlayerPaymentMethodId> paymentMethod =
    row.playerPaymentMethodId.is_null() ? std::nullopt
                                        : strongFromColumn<billing_api::PlayerPaymentMethodId>(static_cast<std::int64_t>(row.playerPaymentMethodId.value()));
  const std::optional<billing_api::PspTxId> providerTx        = optionalText<billing_api::PspTxId>(row.paymentProviderTransactionId, broken);
  const std::optional<billing_api::ProviderPayload> request   = optionalText<billing_api::ProviderPayload>(row.requestToPaymentProvider, broken);
  const std::optional<billing_api::ProviderPayload> response  = optionalText<billing_api::ProviderPayload>(row.paymentProviderResponse, broken);
  const std::optional<billing_api::ManagerComment> commentary = optionalText<billing_api::ManagerComment>(row.commentary, broken);
  const std::optional<billing_api::FiscalReceiptId> receipt   = optionalText<billing_api::FiscalReceiptId>(row.fiscalReceiptId, broken);
  if (broken || !id || !uuid.value || !player || !type || !moneyType || !currency || !amount || !fee || !countryTax || !provider ||
      (!row.resolutionId.is_null() && !resolution) || (!row.playerPaymentMethodId.is_null() && !paymentMethod))
  {
    return Outcome<PaymentTransactionData>::fail(internal("payment_transaction row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PaymentTransactionData> made = PaymentTransactionDataValidator::create(PaymentTransactionData::Fields{
    .id                              = *id,
    .uuid                            = *uuid.value,
    .player_id                       = *player,
    .type_id                         = *type,
    .money_type_id                   = *moneyType,
    .currency_id                     = *currency,
    .amount                          = *amount,
    .fee                             = *fee,
    .country_tax                     = *countryTax,
    .resolution_id                   = resolution,
    .psp_id                          = *provider,
    .player_payment_method_id        = paymentMethod,
    .payment_provider_transaction_id = providerTx,
    .request_to_payment_provider     = request,
    .payment_provider_response       = response,
    .commentary                      = commentary,
    .fiscal_receipt_id               = receipt,
    .created_at                      = row.createdAt.value(),
  });
  if (!made.model)
  {
    return Outcome<PaymentTransactionData>::fail(internal("payment_transaction row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return Outcome<PaymentTransactionData>::of(*made.model);
}

// Every row of a result as models, in its order; the first broken row fails them all.
template<typename Result>
Outcome<std::vector<PaymentTransactionData>> allOf(Result& result)
{
  std::vector<PaymentTransactionData> rows;
  for (const auto& row : result)
  {
    Outcome<PaymentTransactionData> data = dataOf(row);
    if (!data.ok())
    {
      return Outcome<std::vector<PaymentTransactionData>>::fail(*data.failure);
    }
    rows.push_back(std::move(*data.value));
  }
  return Outcome<std::vector<PaymentTransactionData>>::of(std::move(rows));
}

// The first row of a result as its model, std::nullopt when there is none.
template<typename Result>
Outcome<std::optional<PaymentTransactionData>> firstOf(Result& result)
{
  for (const auto& row : result)
  {
    Outcome<PaymentTransactionData> data = dataOf(row);
    if (!data.ok())
    {
      return Outcome<std::optional<PaymentTransactionData>>::fail(*data.failure);
    }
    return Outcome<std::optional<PaymentTransactionData>>::of(std::move(*data.value));
  }
  return Outcome<std::optional<PaymentTransactionData>>::of(std::nullopt);
}

std::vector<std::int64_t> typeIds(const std::vector<billing_api::TransactionType>& types) noexcept
{
  std::vector<std::int64_t> ids;
  for (const billing_api::TransactionType type : types)
  {
    ids.push_back(enumColumn(type));
  }
  return ids;
}

} // namespace

Outcome<PaymentTransactionData> appendRow(BillingTx& tx, const NewPaymentTransactionData& row) noexcept
{
  return run<PaymentTransactionData>(
    tx,
    [&tx, &row]()
    {
      const db::billing::PaymentTransaction table{};
      auto inserted = tx.connection()(
        sqlpp::postgresql::insert_into(table)
          .set(table.uuid     = row.uuid().value(),
               table.playerId = static_cast<std::int64_t>(row.player_id().value()),
               table.typeId   = enumColumn(row.type_id()),
               table.resolutionId =
                 row.resolution_id() ? sqlpp::value_or_null(enumColumn(*row.resolution_id())) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.moneyTypeId                  = enumColumn(row.money_type_id()),
               table.currencyId                   = enumColumn(row.currency_id()),
               table.amount                       = row.amount().value(),
               table.fee                          = row.fee().value(),
               table.countryTax                   = row.country_tax().value(),
               table.pspId                        = enumColumn(row.psp_id()),
               table.playerPaymentMethodId        = row.player_payment_method_id() ? sqlpp::value_or_null(row.player_payment_method_id()->value())
                                                                                   : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.paymentProviderTransactionId = row.payment_provider_transaction_id() ? sqlpp::value_or_null(row.payment_provider_transaction_id()->value())
                                                                                          : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.requestToPaymentProvider     = row.request_to_payment_provider() ? sqlpp::value_or_null(row.request_to_payment_provider()->value())
                                                                                      : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.paymentProviderResponse      = row.payment_provider_response() ? sqlpp::value_or_null(row.payment_provider_response()->value())
                                                                                    : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.commentary = row.commentary() ? sqlpp::value_or_null(row.commentary()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null))
          .returning(sqlpp::all_of(table)));
      const Outcome<std::optional<PaymentTransactionData>> stored = firstOf(inserted);
      if (!stored.ok())
      {
        return Outcome<PaymentTransactionData>::fail(*stored.failure);
      }
      if (!*stored.value)
      {
        return Outcome<PaymentTransactionData>::fail(internal("payment_transaction insert returned no row"));
      }
      return Outcome<PaymentTransactionData>::of(**stored.value);
    });
}

Outcome<std::optional<PaymentTransactionData>> latestRow(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  return run<std::optional<PaymentTransactionData>>(
    tx,
    [&tx, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.desc()).limit(1U));
      return firstOf(result);
    });
}

Outcome<std::optional<PaymentTransactionData>> latestRowLocked(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  return run<std::optional<PaymentTransactionData>>(
    tx,
    [&tx, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      // Every row of the uuid, locked; the latest is the last one.
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()).for_update());
      Outcome<std::vector<PaymentTransactionData>> rows = allOf(result);
      if (!rows.ok())
      {
        return Outcome<std::optional<PaymentTransactionData>>::fail(*rows.failure);
      }
      if (rows.value->empty())
      {
        return Outcome<std::optional<PaymentTransactionData>>::of(std::nullopt);
      }
      return Outcome<std::optional<PaymentTransactionData>>::of(rows.value->back());
    });
}

Outcome<std::optional<PaymentTransactionData>> latestRowByPspTxId(BillingTx& tx, const billing_api::PspTxId& pspTxId) noexcept
{
  return run<std::optional<PaymentTransactionData>>(tx,
                                                    [&tx, &pspTxId]()
                                                    {
                                                      const db::billing::PaymentTransaction table{};
                                                      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                                      .from(table)
                                                                                      .where(table.paymentProviderTransactionId == std::string(pspTxId.value()))
                                                                                      .order_by(table.id.desc())
                                                                                      .limit(1U));
                                                      return firstOf(result);
                                                    });
}

Outcome<std::vector<PaymentTransactionData>> history(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  return run<std::vector<PaymentTransactionData>>(
    tx,
    [&tx, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()));
      return allOf(result);
    });
}

Outcome<std::optional<PaymentTransactionData>> rowById(BillingTx& tx, const billing_api::PaymentTransactionRowId& id) noexcept
{
  return run<std::optional<PaymentTransactionData>>(tx,
                                                    [&tx, &id]()
                                                    {
                                                      const db::billing::PaymentTransaction table{};
                                                      auto result =
                                                        tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
                                                      return firstOf(result);
                                                    });
}

Outcome<std::optional<PaymentTransactionData>> firstRowOfType(BillingTx& tx, const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return run<std::optional<PaymentTransactionData>>(tx,
                                                    [&tx, &uuid, type]()
                                                    {
                                                      const db::billing::PaymentTransaction table{};
                                                      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                                      .from(table)
                                                                                      .where(table.uuid == uuid.value() && table.typeId == enumColumn(type))
                                                                                      .order_by(table.id.asc())
                                                                                      .limit(1U));
                                                      return firstOf(result);
                                                    });
}

Outcome<std::optional<PaymentTransactionData>> latestRowOfType(BillingTx& tx, const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return run<std::optional<PaymentTransactionData>>(tx,
                                                    [&tx, &uuid, type]()
                                                    {
                                                      const db::billing::PaymentTransaction table{};
                                                      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                                      .from(table)
                                                                                      .where(table.uuid == uuid.value() && table.typeId == enumColumn(type))
                                                                                      .order_by(table.id.desc())
                                                                                      .limit(1U));
                                                      return firstOf(result);
                                                    });
}

Outcome<std::vector<PaymentTransactionData>> playerRows(BillingTx& tx,
                                                        const billing_api::PlayerId& player,
                                                        const std::vector<billing_api::TransactionType>& types,
                                                        std::optional<std::chrono::system_clock::time_point> since) noexcept
{
  return run<std::vector<PaymentTransactionData>>(tx,
                                                  [&tx, &player, &types, since]()
                                                  {
                                                    const db::billing::PaymentTransaction table{};
                                                    const std::vector<std::int64_t> ids              = typeIds(types);
                                                    const std::chrono::system_clock::time_point from = since.value_or(std::chrono::system_clock::time_point{});
                                                    auto result                                      = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                                                                    .from(table)
                                                                                    .where(table.playerId == static_cast<std::int64_t>(player.value()) &&
                                                                                           table.typeId.in(sqlpp::value_list(ids)) && table.createdAt >= from)
                                                                                    .order_by(table.id.desc()));
                                                    return allOf(result);
                                                  });
}

Outcome<std::vector<PaymentTransactionData>> allPlayerRows(BillingTx& tx, const billing_api::PlayerId& player) noexcept
{
  return run<std::vector<PaymentTransactionData>>(
    tx,
    [&tx, &player]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = tx.connection()(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.playerId == static_cast<std::int64_t>(player.value())).order_by(table.id.asc()));
      return allOf(result);
    });
}

Outcome<std::uint64_t> setReceipt(BillingTx& tx, const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  return run<std::uint64_t>(tx,
                            [&tx, &uuid, &receipt]()
                            {
                              const db::billing::PaymentTransaction table{};
                              const std::uint64_t updated =
                                tx.connection()(sqlpp::update(table).set(table.fiscalReceiptId = receipt.value()).where(table.uuid == uuid.value()));
                              return Outcome<std::uint64_t>::of(updated);
                            });
}

Outcome<std::vector<PaymentTransactionData>> latestRowsWithTypes(BillingTx& tx, const std::vector<billing_api::TransactionType>& types) noexcept
{
  return run<std::vector<PaymentTransactionData>>(
    tx,
    [&tx, &types]()
    {
      const db::billing::PaymentTransaction table{};
      const db::billing::PaymentTransaction later{};
      const std::vector<std::int64_t> ids = typeIds(types);
      // The rows that have no later row of the same uuid, of the given types.
      const auto newer = later.as(sqlpp::alias::a);
      auto result      = tx.connection()(sqlpp::select(sqlpp::all_of(table))
                                      .from(table)
                                      .where(table.typeId.in(sqlpp::value_list(ids)) &&
                                             !sqlpp::exists(sqlpp::select(newer.id).from(newer).where(newer.uuid == table.uuid && newer.id > table.id)))
                                      .order_by(table.id.asc()));
      return allOf(result);
    });
}

} // namespace billing::storage
