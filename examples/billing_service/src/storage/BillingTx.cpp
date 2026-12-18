#include "storage/BillingTx.hpp"

// Generated at build time from db/billing/schema.sql: db::billing::PaymentTransaction, db::billing::Psp, …
#include "db/billing.h"
#include "generated/cpp/clients/LedgerServiceAdminClient.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/models/storage/CountryTaxDataValidator.hpp"
#include "generated/cpp/models/storage/KycCardDataValidator.hpp"
#include "generated/cpp/models/storage/PaymentTransactionDataValidator.hpp"
#include "generated/cpp/models/storage/PspDataValidator.hpp"
#include "generated/cpp/models/storage/PspHintsDataValidator.hpp"
#include "storage/detail/BillingRows.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/PostgresColumns.hpp>
#include <boxpp/service/storage/postgres/PostgresRows.hpp>
#include <sqlpp11/custom_query.h>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>
#include <sqlpp11/verbatim.h>

// `auto` in this file names only sqlpp11's types (a statement, a result, a row).

namespace billing
{

namespace
{

// The method a select found, else the one an insert of `method` makes (today's select-then-insert).
template<typename Found>
boxpp::StorageResult<PlayerPaymentMethodData> foundOrInserted(sqlpp::postgresql::connection& connection, Found& found, const NewPlayerPaymentMethodData& method)
{
  const boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> existing =
    storage::firstOf<PlayerPaymentMethodData>(found,
                                              [](const auto& row)
                                              {
                                                return storage::getPaymentMethodOf(row);
                                              });

  if (!existing.ok())
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::ofError(boxpp::errorOf(existing));
  }

  if (*existing.value)
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::of(**existing.value);
  }

  const db::billing::PlayerPaymentMethod table{};
  const std::string account = method.paymentAccount() ? std::string(method.paymentAccount()->value()) : std::string();

  auto inserted = connection(sqlpp::postgresql::insert_into(table)
                               .set(table.playerId       = static_cast<std::int64_t>(method.playerId().value()),
                                    table.pspId          = boxpp::enumColumn(method.pspId()),
                                    table.data           = std::string(method.data().value()),
                                    table.paymentAccount = account)
                               .returning(sqlpp::all_of(table)));

  const boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> stored =
    storage::firstOf<PlayerPaymentMethodData>(inserted,
                                              [](const auto& row)
                                              {
                                                return storage::getPaymentMethodOf(row);
                                              });

  if (!stored.ok())
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::ofError(boxpp::errorOf(stored));
  }

  if (!*stored.value)
  {
    return boxpp::StorageResult<PlayerPaymentMethodData>::ofError(boxpp::StorageErrorType::Unavailable, "player_payment_method insert returned no row");
  }

  return boxpp::StorageResult<PlayerPaymentMethodData>::of(**stored.value);
}

} // namespace

BillingTx::BillingTx(boxpp::SqlTransaction& sql,
                     const billing_api::LedgerServiceAdminClient& ledgerAdmin,
                     const std::function<boxpp::RmqClient&()>& events) noexcept
  : sql_(sql)
  , connection_(sql.connection())
  , ledgerAdmin_(ledgerAdmin)
  , events_(events)
{
}

boxpp::StorageResult<PaymentTransactionData> BillingTx::appendRow(const NewPaymentTransactionData& row) noexcept
{
  return sql_.run<PaymentTransactionData>(
    [this, &row]()
    {
      const db::billing::PaymentTransaction table{};

      auto inserted = connection_(
        sqlpp::postgresql::insert_into(table)
          .set(table.uuid     = row.uuid().value(),
               table.playerId = static_cast<std::int64_t>(row.playerId().value()),
               table.typeId   = boxpp::enumColumn(row.typeId()),
               table.resolutionId =
                 row.resolutionId() ? sqlpp::value_or_null(boxpp::enumColumn(*row.resolutionId())) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.moneyTypeId = boxpp::enumColumn(row.moneyTypeId()),
               table.currencyId  = boxpp::enumColumn(row.currencyId()),
               table.amount      = row.amount().value(),
               table.fee         = row.fee().value(),
               table.countryTax  = row.countryTax().value(),
               table.pspId       = boxpp::enumColumn(row.pspId()),
               table.playerPaymentMethodId =
                 row.playerPaymentMethodId() ? sqlpp::value_or_null(row.playerPaymentMethodId()->value()) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.pspTransactionId =
                 row.pspTransactionId() ? sqlpp::value_or_null(row.pspTransactionId()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.requestToPsp = row.requestToPsp() ? sqlpp::value_or_null(row.requestToPsp()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.pspResponse  = row.pspResponse() ? sqlpp::value_or_null(row.pspResponse()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.commentary   = row.commentary() ? sqlpp::value_or_null(row.commentary()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null))
          .returning(sqlpp::all_of(table)));

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> stored =
        boxpp::firstModel<PaymentTransactionDataValidator>(inserted, "payment_transaction");

      if (!stored.ok())
      {
        return boxpp::StorageResult<PaymentTransactionData>::ofError(boxpp::errorOf(stored));
      }

      if (!*stored.value)
      {
        return boxpp::StorageResult<PaymentTransactionData>::ofError(boxpp::StorageErrorType::Unavailable, "payment_transaction insert returned no row");
      }

      return boxpp::StorageResult<PaymentTransactionData>::of(**stored.value);
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getLatestRow(const boxpp::Uuid& uuid) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.desc()).limit(1U));
      return boxpp::firstModel<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getLatestRowLocked(const boxpp::Uuid& uuid) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      // Every row of the uuid, locked; the latest is the last one.
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()).for_update());
      boxpp::StorageResult<std::vector<PaymentTransactionData>> rows = boxpp::modelsFrom<PaymentTransactionDataValidator>(result, "payment_transaction");
      if (!rows.ok())
      {
        return boxpp::StorageResult<std::optional<PaymentTransactionData>>::ofError(boxpp::errorOf(rows));
      }

      if (rows.value->empty())
      {
        return boxpp::StorageResult<std::optional<PaymentTransactionData>>::of(std::nullopt);
      }

      return boxpp::StorageResult<std::optional<PaymentTransactionData>>::of(rows.value->back());
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getLatestRowByPspTxId(const billing_api::PspTxId& pspTxId) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &pspTxId]()
    {
      const db::billing::PaymentTransaction table{};

      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspTransactionId == std::string(pspTxId.value())).order_by(table.id.desc()).limit(1U));

      return boxpp::firstModel<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingTx::getHistory(const boxpp::Uuid& uuid) noexcept
{
  return sql_.run<std::vector<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()));
      return boxpp::modelsFrom<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getRowById(const billing_api::PaymentTransactionRowId& id) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &id]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
      return boxpp::firstModel<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getFirstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &uuid, type]()
    {
      const db::billing::PaymentTransaction table{};

      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.uuid == uuid.value() && table.typeId == boxpp::enumColumn(type))
                                  .order_by(table.id.asc())
                                  .limit(1U));

      return boxpp::firstModel<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::optional<PaymentTransactionData>> BillingTx::getLatestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return sql_.run<std::optional<PaymentTransactionData>>(
    [this, &uuid, type]()
    {
      const db::billing::PaymentTransaction table{};

      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.uuid == uuid.value() && table.typeId == boxpp::enumColumn(type))
                                  .order_by(table.id.desc())
                                  .limit(1U));

      return boxpp::firstModel<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingTx::getPlayerRows(const billing_api::PlayerId& player,
                                                                                   const std::vector<billing_api::TransactionType>& types,
                                                                                   std::optional<std::chrono::system_clock::time_point> since) noexcept
{
  return sql_.run<std::vector<PaymentTransactionData>>(
    [this, &player, &types, since]()
    {
      const db::billing::PaymentTransaction table{};
      const std::vector<std::int64_t> ids              = boxpp::enumColumns(types);
      const std::chrono::system_clock::time_point from = since.value_or(std::chrono::system_clock::time_point{});

      auto result =
        connection_(sqlpp::select(sqlpp::all_of(table))
                      .from(table)
                      .where(table.playerId == static_cast<std::int64_t>(player.value()) && table.typeId.in(sqlpp::value_list(ids)) && table.createdAt >= from)
                      .order_by(table.id.desc()));

      return boxpp::modelsFrom<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingTx::getAllPlayerRows(const billing_api::PlayerId& player) noexcept
{
  return sql_.run<std::vector<PaymentTransactionData>>(
    [this, &player]()
    {
      const db::billing::PaymentTransaction table{};

      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.playerId == static_cast<std::int64_t>(player.value())).order_by(table.id.asc()));

      return boxpp::modelsFrom<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<std::uint64_t> BillingTx::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  return sql_.run<std::uint64_t>(
    [this, &uuid, &receipt]()
    {
      const db::billing::PaymentTransaction table{};
      const std::uint64_t updated = connection_(sqlpp::update(table).set(table.fiscalReceiptId = receipt.value()).where(table.uuid == uuid.value()));
      return boxpp::StorageResult<std::uint64_t>::of(updated);
    });
}

boxpp::StorageResult<std::vector<PaymentTransactionData>> BillingTx::getLatestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) noexcept
{
  return sql_.run<std::vector<PaymentTransactionData>>(
    [this, &types]()
    {
      const db::billing::PaymentTransaction table{};
      const db::billing::PaymentTransaction later{};
      const std::vector<std::int64_t> ids = boxpp::enumColumns(types);
      // The rows that have no later row of the same uuid, of the given types.
      const auto newer = later.as(sqlpp::alias::a);

      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.typeId.in(sqlpp::value_list(ids)) &&
                                         !sqlpp::exists(sqlpp::select(newer.id).from(newer).where(newer.uuid == table.uuid && newer.id > table.id)))
                                  .order_by(table.id.asc()));

      return boxpp::modelsFrom<PaymentTransactionDataValidator>(result, "payment_transaction");
    });
}

boxpp::StorageResult<void> BillingTx::lockPlayerDeposits(const billing_api::PlayerId& player) noexcept
{
  return execute("SELECT pg_advisory_xact_lock(hashtextextended('billing-deposit-" + std::to_string(player.value()) + "', 0))");
}

billing_api::LedgerServiceAdminAtLeastOnce BillingTx::getLedgerAtLeastOnce(const boxpp::Uuid& payment) noexcept
{
  return sql_.atLeastOnce(ledgerAdmin_, payment.value());
}

boxpp::RmqAtLeastOnce BillingTx::getEventsAtLeastOnce() noexcept
{
  return sql_.atLeastOnce(events_());
}

boxpp::StorageResult<std::optional<PspData>> BillingTx::getPsp(billing_api::PspId id) noexcept
{
  return sql_.run<std::optional<PspData>>(
    [this, id]()
    {
      const db::billing::Psp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == boxpp::enumColumn(id)));
      return boxpp::firstModel<PspDataValidator>(result, "psp");
    });
}

boxpp::StorageResult<std::vector<PspData>> BillingTx::getPsps() noexcept
{
  return sql_.run<std::vector<PspData>>(
    [this]()
    {
      const db::billing::Psp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).unconditionally().order_by(table.id.asc()));
      return boxpp::modelsFrom<PspDataValidator>(result, "psp");
    });
}

boxpp::StorageResult<std::optional<PspHintsData>> BillingTx::getHints(billing_api::PspId id, billing_api::Currency currency) noexcept
{
  return sql_.run<std::optional<PspHintsData>>(
    [this, id, currency]()
    {
      const db::billing::HintsPerCurrencyPerPsp table{};

      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == boxpp::enumColumn(id) && table.currencyId == boxpp::enumColumn(currency)));

      return boxpp::firstModel<PspHintsDataValidator>(result, "hints_per_currency_per_psp");
    });
}

boxpp::StorageResult<std::vector<PspHintsData>> BillingTx::getHintsOf(billing_api::PspId id) noexcept
{
  return sql_.run<std::vector<PspHintsData>>(
    [this, id]()
    {
      const db::billing::HintsPerCurrencyPerPsp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == boxpp::enumColumn(id)).order_by(table.currencyId.asc()));
      return boxpp::modelsFrom<PspHintsDataValidator>(result, "hints_per_currency_per_psp");
    });
}

boxpp::StorageResult<std::vector<PspHintsData>> BillingTx::getVisibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept
{
  return sql_.run<std::vector<PspHintsData>>(
    [this, &country, &player]()
    {
      const db::billing::Psp psp{};
      const db::billing::PspPerCountry perCountry{};
      const db::billing::HintsPerCurrencyPerPsp hints{};
      const db::billing::PspPerPlayer perPlayer{};
      const std::int64_t countryId = static_cast<std::int64_t>(country.value());
      const std::int64_t playerId  = static_cast<std::int64_t>(player.value());
      // A provider with no live per-player rows is everyone's; once one exists, only the players listed see it
      // (today's GE:183-190).
      auto restricted = sqlpp::exists(sqlpp::select(perPlayer.pspId).from(perPlayer).where(perPlayer.pspId == psp.id && perPlayer.archivedAt.is_null()));

      auto allowed = sqlpp::exists(
        sqlpp::select(perPlayer.pspId).from(perPlayer).where(perPlayer.pspId == psp.id && perPlayer.playerId == playerId && perPlayer.archivedAt.is_null()));

      // TODO(billing): today's query has no ORDER BY (GE:178-199); here the rows come by provider and currency.
      auto result = connection_(sqlpp::select(sqlpp::all_of(hints))
                                  .from(psp.join(perCountry)
                                          .on(perCountry.countryId == countryId && perCountry.pspId == psp.id && perCountry.archivedAt.is_null())
                                          .join(hints)
                                          .on(hints.pspId == psp.id))
                                  .where(psp.active == true && psp.archivedAt.is_null() && (!restricted || allowed))
                                  .order_by(hints.pspId.asc(), hints.currencyId.asc()));

      return boxpp::modelsFrom<PspHintsDataValidator>(result, "hints_per_currency_per_psp");
    });
}

boxpp::StorageResult<std::vector<CountryTaxData>> BillingTx::getCountryTaxes(billing_api::PspId id, const billing_api::CountryId& country) noexcept
{
  return sql_.run<std::vector<CountryTaxData>>(
    [this, id, &country]()
    {
      const db::billing::PspPerCountry perCountry{};
      const db::billing::Psp psp{};
      const db::billing::CountryTax tax{};
      const std::int64_t countryId = static_cast<std::int64_t>(country.value());

      // TODO(billing): today's query (PPM:146-169) doesn't look at the per-country row's archived_at; kept.
      auto result = connection_(sqlpp::select(sqlpp::all_of(tax))
                                  .from(perCountry.join(psp)
                                          .on(psp.id == perCountry.pspId && psp.id == boxpp::enumColumn(id))
                                          .join(tax)
                                          .on(tax.countryId == perCountry.countryId && tax.currencyId == psp.currencyId && tax.archivedAt.is_null()))
                                  .where(perCountry.pspId == boxpp::enumColumn(id) && perCountry.countryId == countryId)
                                  .order_by(tax.taxTypeId.asc()));

      return boxpp::modelsFrom<CountryTaxDataValidator>(result, "country_tax");
    });
}

boxpp::StorageResult<void> BillingTx::addPsp(const PspCreate& psp) noexcept
{
  return sql_.guarded(
    [this, &psp]() -> boxpp::StorageResult<void>
    {
      // The id is the PspId (today's AUTO_INCREMENT had to happen to equal it, GE:51-57). sqlpp11's
      // table takes `id` as generated by the database, so this insert is written out, its values escaped by sqlpp11.
      const std::string exposure = psp.exposureRuleApplies() ? "TRUE" : "FALSE";
      connection_.execute(
        sqlpp::custom_query(sqlpp::verbatim("INSERT INTO psp (id, name, currency_id, logo_url, exposure_rule_applies, active, updated_at) VALUES ("),
                            sqlpp::value(boxpp::enumColumn(psp.id())),
                            sqlpp::verbatim(","),
                            sqlpp::value(std::string(psp.name().value())),
                            sqlpp::verbatim(","),
                            sqlpp::value(boxpp::enumColumn(psp.currencyId())),
                            sqlpp::verbatim(","),
                            psp.logoUrl() ? sqlpp::value_or_null(std::string(psp.logoUrl()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
                            sqlpp::verbatim("," + exposure + ", TRUE, now())")));
      const db::billing::HintsPerCurrencyPerPsp hints{};
      connection_(sqlpp::insert_into(hints).set(hints.pspId             = boxpp::enumColumn(psp.id()),
                                                hints.currencyId        = boxpp::enumColumn(psp.currencyId()),
                                                hints.minDeposit        = psp.minDeposit().value(),
                                                hints.maxDeposit        = psp.maxDeposit().value(),
                                                hints.defaultDeposit    = psp.defaultDeposit().value(),
                                                hints.depositHints      = boxpp::jsonArrayColumn(psp.depositHints()),
                                                hints.withdrawalSteps   = boxpp::jsonArrayColumn(psp.withdrawalSteps()),
                                                hints.maxWithdrawal     = psp.maxWithdrawal().value(),
                                                hints.defaultWithdrawal = psp.defaultWithdrawal().value(),
                                                hints.withdrawalHints   = boxpp::jsonArrayColumn(psp.withdrawalHints())));
      return boxpp::StorageResult<void>::of();
    });
}

boxpp::StorageResult<void> BillingTx::updatePsp(const PspUpdate& update) noexcept
{
  const boxpp::StorageResult<std::optional<PspData>> psp = getPsp(update.id());
  if (!psp.ok())
  {
    return boxpp::StorageResult<void>::ofError(boxpp::errorOf(psp));
  }

  const boxpp::StorageResult<std::vector<PspHintsData>> hintsOf = getHintsOf(update.id());
  if (!hintsOf.ok())
  {
    return boxpp::StorageResult<void>::ofError(boxpp::errorOf(hintsOf));
  }

  const PspHintsData* const first = boxpp::firstOf(*hintsOf.value);
  if (!*psp.value || !first)
  {
    return boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable,
                                               "payment provider " + billing_api::toStringStd(update.id()) + " has no row or no hints row to update");
  }

  const PspData& was = **psp.value;
  // Today's new hints row takes the body's currency, else the first joined hints row's (GE:121).
  const billing_api::Currency hintsCurrency = update.currencyId().value_or(first->currencyId());
  const PspHintsData* base                  = first;
  for (const PspHintsData& row : *hintsOf.value)
  {
    if (row.currencyId() == hintsCurrency)
    {
      base = &row;
    }
  }

  const bool hasTargetRow = base->currencyId() == hintsCurrency;
  return sql_.guarded(
    [this, &update, &was, base, hintsCurrency, hasTargetRow]() -> boxpp::StorageResult<void>
    {
      const db::billing::Psp table{};
      const std::optional<billing_api::Url> logo = update.logoUrl() ? update.logoUrl() : was.logoUrl();
      connection_(sqlpp::update(table)
                    .set(table.name                = std::string(update.name().value_or(was.name()).value()),
                         table.currencyId          = boxpp::enumColumn(update.currencyId().value_or(was.currencyId())),
                         table.logoUrl             = logo ? sqlpp::value_or_null(std::string(logo->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
                         table.exposureRuleApplies = update.exposureRuleApplies().value_or(was.exposureRuleApplies()),
                         table.updatedAt           = boxpp::microsecondsNow())
                    .where(table.id == boxpp::enumColumn(update.id())));
      const db::billing::HintsPerCurrencyPerPsp hints{};
      const std::int64_t minDeposit        = update.minDeposit().value_or(base->minDeposit()).value();
      const std::int64_t maxDeposit        = update.maxDeposit().value_or(base->maxDeposit()).value();
      const std::int64_t defaultDeposit    = update.defaultDeposit().value_or(base->defaultDeposit()).value();
      const std::string depositHints       = boxpp::jsonArrayColumn(update.depositHints().value_or(base->depositHints()));
      const std::string withdrawalSteps    = boxpp::jsonArrayColumn(update.withdrawalSteps().value_or(base->withdrawalSteps()));
      const std::int64_t maxWithdrawal     = update.maxWithdrawal().value_or(base->maxWithdrawal()).value();
      const std::int64_t defaultWithdrawal = update.defaultWithdrawal().value_or(base->defaultWithdrawal()).value();
      const std::string withdrawalHints    = boxpp::jsonArrayColumn(update.withdrawalHints().value_or(base->withdrawalHints()));
      if (hasTargetRow)
      {
        connection_(sqlpp::update(hints)
                      .set(hints.minDeposit        = minDeposit,
                           hints.maxDeposit        = maxDeposit,
                           hints.defaultDeposit    = defaultDeposit,
                           hints.depositHints      = depositHints,
                           hints.withdrawalSteps   = withdrawalSteps,
                           hints.maxWithdrawal     = maxWithdrawal,
                           hints.defaultWithdrawal = defaultWithdrawal,
                           hints.withdrawalHints   = withdrawalHints)
                      .where(hints.pspId == boxpp::enumColumn(update.id()) && hints.currencyId == boxpp::enumColumn(hintsCurrency)));
        return boxpp::StorageResult<void>::of();
      }

      connection_(sqlpp::insert_into(hints).set(hints.pspId             = boxpp::enumColumn(update.id()),
                                                hints.currencyId        = boxpp::enumColumn(hintsCurrency),
                                                hints.minDeposit        = minDeposit,
                                                hints.maxDeposit        = maxDeposit,
                                                hints.defaultDeposit    = defaultDeposit,
                                                hints.depositHints      = depositHints,
                                                hints.withdrawalSteps   = withdrawalSteps,
                                                hints.maxWithdrawal     = maxWithdrawal,
                                                hints.defaultWithdrawal = defaultWithdrawal,
                                                hints.withdrawalHints   = withdrawalHints));
      return boxpp::StorageResult<void>::of();
    });
}

boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> BillingTx::getPaymentMethod(const billing_api::PlayerPaymentMethodId& id) noexcept
{
  return sql_.run<std::optional<PlayerPaymentMethodData>>(
    [this, &id]()
    {
      const db::billing::PlayerPaymentMethod table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
      return storage::firstOf<PlayerPaymentMethodData>(result,
                                                       [](const auto& row)
                                                       {
                                                         return storage::getPaymentMethodOf(row);
                                                       });
    });
}

boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> BillingTx::getPaymentMethods(const billing_api::PlayerId& player) noexcept
{
  return sql_.run<std::vector<PlayerPaymentMethodData>>(
    [this, &player]()
    {
      const db::billing::PlayerPaymentMethod table{};

      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.playerId == static_cast<std::int64_t>(player.value()))
                                  .order_by(table.createdAt.asc(), table.id.asc()));

      return storage::allOf<PlayerPaymentMethodData>(result,
                                                     [](const auto& row)
                                                     {
                                                       return storage::getPaymentMethodOf(row);
                                                     });
    });
}

boxpp::StorageResult<PlayerPaymentMethodData> BillingTx::savePaymentMethod(const NewPlayerPaymentMethodData& method) noexcept
{
  return sql_.run<PlayerPaymentMethodData>(
    [this, &method]()
    {
      const db::billing::PlayerPaymentMethod table{};
      const std::string account = method.paymentAccount() ? std::string(method.paymentAccount()->value()) : std::string();

      // TODO(billing): two concurrent saves of one new account both miss the select and the second insert breaks
      // the unique key (a Duplicate storage failure); today's code swallowed that error (PPM:171-204).
      auto found = connection_(sqlpp::select(sqlpp::all_of(table))
                                 .from(table)
                                 .where(table.playerId == static_cast<std::int64_t>(method.playerId().value()) &&
                                        table.pspId == boxpp::enumColumn(method.pspId()) && table.paymentAccount == account)
                                 .order_by(table.id.asc())
                                 .limit(1U));

      return foundOrInserted(connection_, found, method);
    });
}

boxpp::StorageResult<PlayerPaymentMethodData> BillingTx::savePaymentMethodByData(const NewPlayerPaymentMethodData& method) noexcept
{
  return sql_.run<PlayerPaymentMethodData>(
    [this, &method]()
    {
      const db::billing::PlayerPaymentMethod table{};

      auto found = connection_(sqlpp::select(sqlpp::all_of(table))
                                 .from(table)
                                 .where(table.playerId == static_cast<std::int64_t>(method.playerId().value()) &&
                                        table.pspId == boxpp::enumColumn(method.pspId()) && table.data == std::string(method.data().value()))
                                 .order_by(table.id.asc())
                                 .limit(1U));

      return foundOrInserted(connection_, found, method);
    });
}

boxpp::StorageResult<std::vector<KycCardData>> BillingTx::getKycCards(const billing_api::PlayerId& player) noexcept
{
  return sql_.run<std::vector<KycCardData>>(
    [this, &player]()
    {
      const db::billing::KycAmlCard table{};

      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.playerId == static_cast<std::int64_t>(player.value()))
                                  .order_by(table.createdAt.asc(), table.verificationId.asc()));

      return boxpp::modelsFrom<KycCardDataValidator>(result, "kyc_aml_card");
    });
}

boxpp::StorageResult<void> BillingTx::saveKycCard(const KycCardData& card) noexcept
{
  return sql_.guarded(
    [this, &card]() -> boxpp::StorageResult<void>
    {
      const db::billing::KycAmlCard table{};
      connection_(sqlpp::insert_into(table).set(
        table.verificationId = std::string(card.verificationId().value()),
        table.playerId       = static_cast<std::int64_t>(card.playerId().value()),
        table.cardMask       = card.cardMask() ? sqlpp::value_or_null(std::string(card.cardMask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.ibanMask       = card.ibanMask() ? sqlpp::value_or_null(std::string(card.ibanMask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.createdAt      = std::chrono::time_point_cast<std::chrono::microseconds>(card.createdAt())));
      return boxpp::StorageResult<void>::of();
    });
}

boxpp::StorageResult<void> BillingTx::execute(const std::string& sql) noexcept
{
  return sql_.execute(sql);
}

} // namespace billing
