#include "billing/storage/ProviderCatalog.hpp"

// Generated at build time from db/billing/schema.sql: db::billing::PaymentProvider, …
#include "billing/core/Failures.hpp"
#include "billing/storage/Columns.hpp"
#include "billing/storage/Run.hpp"
#include "db/billing.h"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"
#include "generated/cpp/enums/TaxTypeConversions.hpp"
#include "generated/cpp/models/storage/CountryTaxDataValidator.hpp"
#include "generated/cpp/models/storage/PaymentProviderDataValidator.hpp"
#include "generated/cpp/models/storage/ProviderHintsDataValidator.hpp"

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <nlohmann/json.hpp>
#include <sqlpp11/custom_query.h>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>
#include <sqlpp11/verbatim.h>

// `auto` in this file names only sqlpp11's types (a statement, a result, a row).

namespace billing::storage
{

namespace
{

using json = nlohmann::json;

// A JSON array column (jsonb, read as text) of amounts, std::nullopt when it isn't an array of
// non-negative integers.
std::optional<std::vector<billing_api::CentsOrZero>> centsArray(const std::string& text) noexcept
{
  const json parsed = json::parse(text, nullptr, false);
  if (parsed.is_discarded() || !parsed.is_array())
  {
    return std::nullopt;
  }
  std::vector<billing_api::CentsOrZero> amounts;
  for (const json& item : parsed)
  {
    if (!item.is_number_integer())
    {
      return std::nullopt;
    }
    const std::optional<billing_api::CentsOrZero> amount = billing_api::CentsOrZero::create(item.get<std::int64_t>()).value;
    if (!amount)
    {
      return std::nullopt;
    }
    amounts.push_back(*amount);
  }
  return amounts;
}

// Amounts as the JSON array text a jsonb column takes.
std::string centsArrayText(const std::vector<billing_api::CentsOrZero>& amounts) noexcept
{
  json array = json::array();
  for (const billing_api::CentsOrZero& amount : amounts)
  {
    array.push_back(amount.value());
  }
  return array.dump(-1, ' ', false, json::error_handler_t::replace);
}

// sqlpp11 reads a timestamp in microseconds; a model's time point may be finer.
std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds> microsecondsNow() noexcept
{
  return std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
}

template<typename Row>
Outcome<PaymentProviderData> providerOf(const Row& row)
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
    return Outcome<PaymentProviderData>::fail(internal("payment_provider row " + std::to_string(row.id.value()) + " breaks its model"));
  }
  const boxpp::CreateResult<PaymentProviderData> made = PaymentProviderDataValidator::create(PaymentProviderData::Fields{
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
    return Outcome<PaymentProviderData>::fail(internal("payment_provider row " + std::to_string(row.id.value()) + ": " + made.error.value_or("")));
  }
  return Outcome<PaymentProviderData>::of(*made.model);
}

template<typename Row>
Outcome<ProviderHintsData> hintsDataOf(const Row& row)
{
  const std::optional<billing_api::PspId> provider         = enumFromColumn<billing_api::PspId>(row.pspId.value());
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
  if (!provider || !currency || !minDeposit || !maxDeposit || !defaultDeposit || !depositHints || !steps || !maxWithdrawal || !defaultWithdrawal ||
      !withdrawHints)
  {
    return Outcome<ProviderHintsData>::fail(internal(which + " breaks its model"));
  }
  const boxpp::CreateResult<ProviderHintsData> made = ProviderHintsDataValidator::create(ProviderHintsData::Fields{
    .psp_id             = *provider,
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
    return Outcome<ProviderHintsData>::fail(internal(which + ": " + made.error.value_or("")));
  }
  return Outcome<ProviderHintsData>::of(*made.model);
}

template<typename Row>
Outcome<CountryTaxData> taxOf(const Row& row)
{
  const std::optional<billing_api::CountryId> country = strongFromColumn<billing_api::CountryId>(static_cast<std::uint32_t>(row.countryId.value()));
  const std::optional<billing_api::Currency> currency = enumFromColumn<billing_api::Currency>(row.currencyId.value());
  const std::optional<billing_api::TaxType> type      = enumFromColumn<billing_api::TaxType>(row.taxTypeId.value());
  const std::optional<billing_api::TaxRatio> ratio    = strongFromColumn<billing_api::TaxRatio>(static_cast<double>(row.ratio.value()));
  if (row.countryId.value() < 0 || row.countryId.value() > static_cast<std::int64_t>(UINT32_MAX) || !country || !currency || !type || !ratio)
  {
    return Outcome<CountryTaxData>::fail(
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
    return Outcome<CountryTaxData>::fail(internal("country_tax row: " + made.error.value_or("")));
  }
  return Outcome<CountryTaxData>::of(*made.model);
}

// Every row of a result through `read`, in its order; the first broken row fails them all.
template<typename Data, typename Result, typename Read>
Outcome<std::vector<Data>> allOf(Result& result, const Read& read)
{
  std::vector<Data> rows;
  for (const auto& row : result)
  {
    Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return Outcome<std::vector<Data>>::fail(*data.failure);
    }
    rows.push_back(std::move(*data.value));
  }
  return Outcome<std::vector<Data>>::of(std::move(rows));
}

// The first row of a result through `read`, std::nullopt when there is none.
template<typename Data, typename Result, typename Read>
Outcome<std::optional<Data>> firstOf(Result& result, const Read& read)
{
  for (const auto& row : result)
  {
    Outcome<Data> data = read(row);
    if (!data.ok())
    {
      return Outcome<std::optional<Data>>::fail(*data.failure);
    }
    return Outcome<std::optional<Data>>::of(std::move(*data.value));
  }
  return Outcome<std::optional<Data>>::of(std::nullopt);
}

} // namespace

Outcome<std::optional<PaymentProviderData>> provider(BillingTx& tx, billing_api::PspId id) noexcept
{
  return run<std::optional<PaymentProviderData>>(tx,
                                                 [&tx, id]()
                                                 {
                                                   const db::billing::PaymentProvider table{};
                                                   auto result =
                                                     tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == enumColumn(id)));
                                                   return firstOf<PaymentProviderData>(result,
                                                                                       [](const auto& row)
                                                                                       {
                                                                                         return providerOf(row);
                                                                                       });
                                                 });
}

Outcome<std::vector<PaymentProviderData>> providers(BillingTx& tx) noexcept
{
  return run<std::vector<PaymentProviderData>>(tx,
                                               [&tx]()
                                               {
                                                 const db::billing::PaymentProvider table{};
                                                 auto result =
                                                   tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).unconditionally().order_by(table.id.asc()));
                                                 return allOf<PaymentProviderData>(result,
                                                                                   [](const auto& row)
                                                                                   {
                                                                                     return providerOf(row);
                                                                                   });
                                               });
}

Outcome<std::optional<ProviderHintsData>> hints(BillingTx& tx, billing_api::PspId id, billing_api::Currency currency) noexcept
{
  return run<std::optional<ProviderHintsData>>(
    tx,
    [&tx, id, currency]()
    {
      const db::billing::HintsPerCurrencyPerPaymentProvider table{};
      auto result =
        tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == enumColumn(id) && table.currencyId == enumColumn(currency)));
      return firstOf<ProviderHintsData>(result,
                                        [](const auto& row)
                                        {
                                          return hintsDataOf(row);
                                        });
    });
}

Outcome<std::vector<ProviderHintsData>> hintsOf(BillingTx& tx, billing_api::PspId id) noexcept
{
  return run<std::vector<ProviderHintsData>>(
    tx,
    [&tx, id]()
    {
      const db::billing::HintsPerCurrencyPerPaymentProvider table{};
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == enumColumn(id)).order_by(table.currencyId.asc()));
      return allOf<ProviderHintsData>(result,
                                      [](const auto& row)
                                      {
                                        return hintsDataOf(row);
                                      });
    });
}

Outcome<std::vector<ProviderHintsData>> visibleHints(BillingTx& tx, const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept
{
  return run<std::vector<ProviderHintsData>>(
    tx,
    [&tx, &country, &player]()
    {
      const db::billing::PaymentProvider provider{};
      const db::billing::PaymentProviderPerCountry perCountry{};
      const db::billing::HintsPerCurrencyPerPaymentProvider hints{};
      const db::billing::PaymentProviderPerPlayer perPlayer{};
      const std::int64_t countryId = static_cast<std::int64_t>(country.value());
      const std::int64_t playerId  = static_cast<std::int64_t>(player.value());
      // A provider with no live per-player rows is everyone's; once one exists, only the players listed see it
      // (today's GE:183-190).
      auto restricted = sqlpp::exists(sqlpp::select(perPlayer.pspId).from(perPlayer).where(perPlayer.pspId == provider.id && perPlayer.archivedAt.is_null()));
      auto allowed    = sqlpp::exists(sqlpp::select(perPlayer.pspId)
                                     .from(perPlayer)
                                     .where(perPlayer.pspId == provider.id && perPlayer.playerId == playerId && perPlayer.archivedAt.is_null()));
      // TODO(billing): today's query has no ORDER BY (GE:178-199); here the rows come by provider and currency.
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(hints))
                                      .from(provider.join(perCountry)
                                              .on(perCountry.countryId == countryId && perCountry.pspId == provider.id && perCountry.archivedAt.is_null())
                                              .join(hints)
                                              .on(hints.pspId == provider.id))
                                      .where(provider.active == true && provider.archivedAt.is_null() && (!restricted || allowed))
                                      .order_by(hints.pspId.asc(), hints.currencyId.asc()));
      return allOf<ProviderHintsData>(result,
                                      [](const auto& row)
                                      {
                                        return hintsDataOf(row);
                                      });
    });
}

Outcome<std::vector<CountryTaxData>> countryTaxes(BillingTx& tx, billing_api::PspId id, const billing_api::CountryId& country) noexcept
{
  return run<std::vector<CountryTaxData>>(
    tx,
    [&tx, id, &country]()
    {
      const db::billing::PaymentProviderPerCountry perCountry{};
      const db::billing::PaymentProvider provider{};
      const db::billing::CountryTax tax{};
      const std::int64_t countryId = static_cast<std::int64_t>(country.value());
      // TODO(billing): today's query (PPM:146-169) doesn't look at the per-country row's archived_at; kept.
      auto result = tx.connection()(sqlpp::select(sqlpp::all_of(tax))
                                      .from(perCountry.join(provider)
                                              .on(provider.id == perCountry.pspId && provider.id == enumColumn(id))
                                              .join(tax)
                                              .on(tax.countryId == perCountry.countryId && tax.currencyId == provider.currencyId && tax.archivedAt.is_null()))
                                      .where(perCountry.pspId == enumColumn(id) && perCountry.countryId == countryId)
                                      .order_by(tax.taxTypeId.asc()));
      return allOf<CountryTaxData>(result,
                                   [](const auto& row)
                                   {
                                     return taxOf(row);
                                   });
    });
}

std::optional<BillingFailure> addProvider(BillingTx& tx, const ProviderCreate& provider) noexcept
{
  return tx.guarded(
    [&tx, &provider]() -> std::optional<BillingFailure>
    {
      // The id is the PspId (today's AUTO_INCREMENT had to happen to equal it, GE:51-57). sqlpp11's
      // table takes `id` as generated by the database, so this insert is written out, its values escaped by sqlpp11.
      const std::string exposure = provider.exposure_rule_applies() ? "TRUE" : "FALSE";
      tx.connection().execute(sqlpp::custom_query(
        sqlpp::verbatim("INSERT INTO payment_provider (id, name, currency_id, logo_url, exposure_rule_applies, active, updated_at) VALUES ("),
        sqlpp::value(enumColumn(provider.id())),
        sqlpp::verbatim(","),
        sqlpp::value(std::string(provider.name().value())),
        sqlpp::verbatim(","),
        sqlpp::value(enumColumn(provider.currency_id())),
        sqlpp::verbatim(","),
        provider.logo_url() ? sqlpp::value_or_null(std::string(provider.logo_url()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        sqlpp::verbatim("," + exposure + ", TRUE, now())")));
      const db::billing::HintsPerCurrencyPerPaymentProvider hints{};
      tx.connection()(sqlpp::insert_into(hints).set(hints.pspId             = enumColumn(provider.id()),
                                                    hints.currencyId        = enumColumn(provider.currency_id()),
                                                    hints.minDeposit        = provider.min_deposit().value(),
                                                    hints.maxDeposit        = provider.max_deposit().value(),
                                                    hints.defaultDeposit    = provider.default_deposit().value(),
                                                    hints.depositHints      = centsArrayText(provider.deposit_hints()),
                                                    hints.withdrawalSteps   = centsArrayText(provider.withdrawal_steps()),
                                                    hints.maxWithdrawal     = provider.max_withdrawal().value(),
                                                    hints.defaultWithdrawal = provider.default_withdrawal().value(),
                                                    hints.withdrawalHints   = centsArrayText(provider.withdrawal_hints())));
      return std::nullopt;
    });
}

std::optional<BillingFailure> updateProvider(BillingTx& tx, const ProviderUpdate& update) noexcept
{
  const Outcome<std::optional<PaymentProviderData>> current = provider(tx, update.id());
  if (!current.ok())
  {
    return current.failure;
  }
  const Outcome<std::vector<ProviderHintsData>> rows = hintsOf(tx, update.id());
  if (!rows.ok())
  {
    return rows.failure;
  }
  const ProviderHintsData* const first = boxpp::firstOf(*rows.value);
  if (!*current.value || !first)
  {
    return internal("payment provider " + billing_api::toStringStd(update.id()) + " has no row or no hints row to update");
  }
  const PaymentProviderData& was = **current.value;
  // Today's new hints row takes the body's currency, else the first joined hints row's (GE:121).
  const billing_api::Currency hintsCurrency = update.currency_id().value_or(first->currency_id());
  const ProviderHintsData* base             = first;
  for (const ProviderHintsData& row : *rows.value)
  {
    if (row.currency_id() == hintsCurrency)
    {
      base = &row;
    }
  }
  const bool hasTargetRow = base->currency_id() == hintsCurrency;
  return tx.guarded(
    [&tx, &update, &was, base, hintsCurrency, hasTargetRow]() -> std::optional<BillingFailure>
    {
      const db::billing::PaymentProvider table{};
      const std::optional<billing_api::Url> logo = update.logo_url() ? update.logo_url() : was.logo_url();
      tx.connection()(sqlpp::update(table)
                        .set(table.name       = std::string(update.name().value_or(was.name()).value()),
                             table.currencyId = enumColumn(update.currency_id().value_or(was.currency_id())),
                             table.logoUrl    = logo ? sqlpp::value_or_null(std::string(logo->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
                             table.exposureRuleApplies = update.exposure_rule_applies().value_or(was.exposure_rule_applies()),
                             table.updatedAt           = microsecondsNow())
                        .where(table.id == enumColumn(update.id())));
      const db::billing::HintsPerCurrencyPerPaymentProvider hints{};
      const std::int64_t minDeposit        = update.min_deposit().value_or(base->min_deposit()).value();
      const std::int64_t maxDeposit        = update.max_deposit().value_or(base->max_deposit()).value();
      const std::int64_t defaultDeposit    = update.default_deposit().value_or(base->default_deposit()).value();
      const std::string depositHints       = centsArrayText(update.deposit_hints().value_or(base->deposit_hints()));
      const std::string withdrawalSteps    = centsArrayText(update.withdrawal_steps().value_or(base->withdrawal_steps()));
      const std::int64_t maxWithdrawal     = update.max_withdrawal().value_or(base->max_withdrawal()).value();
      const std::int64_t defaultWithdrawal = update.default_withdrawal().value_or(base->default_withdrawal()).value();
      const std::string withdrawalHints    = centsArrayText(update.withdrawal_hints().value_or(base->withdrawal_hints()));
      if (hasTargetRow)
      {
        tx.connection()(sqlpp::update(hints)
                          .set(hints.minDeposit        = minDeposit,
                               hints.maxDeposit        = maxDeposit,
                               hints.defaultDeposit    = defaultDeposit,
                               hints.depositHints      = depositHints,
                               hints.withdrawalSteps   = withdrawalSteps,
                               hints.maxWithdrawal     = maxWithdrawal,
                               hints.defaultWithdrawal = defaultWithdrawal,
                               hints.withdrawalHints   = withdrawalHints)
                          .where(hints.pspId == enumColumn(update.id()) && hints.currencyId == enumColumn(hintsCurrency)));
        return std::nullopt;
      }
      tx.connection()(sqlpp::insert_into(hints).set(hints.pspId             = enumColumn(update.id()),
                                                    hints.currencyId        = enumColumn(hintsCurrency),
                                                    hints.minDeposit        = minDeposit,
                                                    hints.maxDeposit        = maxDeposit,
                                                    hints.defaultDeposit    = defaultDeposit,
                                                    hints.depositHints      = depositHints,
                                                    hints.withdrawalSteps   = withdrawalSteps,
                                                    hints.maxWithdrawal     = maxWithdrawal,
                                                    hints.defaultWithdrawal = defaultWithdrawal,
                                                    hints.withdrawalHints   = withdrawalHints));
      return std::nullopt;
    });
}

} // namespace billing::storage
