#include "billing/storage/BillingTx.hpp"

// Generated at build time from db/billing/schema.sql: db::billing::PaymentTransaction, db::billing::Psp, …
#include "billing/core/Failures.hpp"
#include "billing/storage/detail/BillingRows.hpp"
#include "billing/storage/detail/Columns.hpp"
#include "billing/storage/detail/SqlppBoundary.hpp"
#include "db/billing.h"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/LedgerCallConversions.hpp"
#include "generated/cpp/enums/OutboxStatusConversions.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <sqlpp11/custom_query.h>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>
#include <sqlpp11/verbatim.h>

// `auto` in this file names only sqlpp11's types (a statement, a result, a row).

namespace billing
{

namespace
{

// payment_transaction's rows of a result as models, in its order; the first broken row fails them all.
template<typename Result>
boxpp::Outcome<std::vector<PaymentTransactionData>> paymentsOf(Result& result)
{
  return storage::allOf<PaymentTransactionData>(result,
                                                [](const auto& row)
                                                {
                                                  return storage::paymentTransactionOf(row);
                                                });
}

// The first payment_transaction row of a result as its model, std::nullopt when there is none.
template<typename Result>
boxpp::Outcome<std::optional<PaymentTransactionData>> firstPaymentOf(Result& result)
{
  return storage::firstOf<PaymentTransactionData>(result,
                                                  [](const auto& row)
                                                  {
                                                    return storage::paymentTransactionOf(row);
                                                  });
}

// The method a select found, else the one an insert of `method` makes (today's select-then-insert).
template<typename Found>
boxpp::Outcome<PlayerPaymentMethodData> foundOrInserted(sqlpp::postgresql::connection& connection, Found& found, const NewPlayerPaymentMethodData& method)
{
  const boxpp::Outcome<std::optional<PlayerPaymentMethodData>> existing = storage::firstOf<PlayerPaymentMethodData>(found,
                                                                                                                    [](const auto& row)
                                                                                                                    {
                                                                                                                      return storage::paymentMethodOf(row);
                                                                                                                    });
  if (!existing.ok())
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::fail(*existing.failure);
  }
  if (*existing.value)
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::of(**existing.value);
  }
  const db::billing::PlayerPaymentMethod table{};
  const std::string account = method.payment_account() ? std::string(method.payment_account()->value()) : std::string();
  auto inserted             = connection(sqlpp::postgresql::insert_into(table)
                               .set(table.playerId       = static_cast<std::int64_t>(method.player_id().value()),
                                    table.pspId          = storage::enumColumn(method.psp_id()),
                                    table.data           = std::string(method.data().value()),
                                    table.paymentAccount = account)
                               .returning(sqlpp::all_of(table)));
  const boxpp::Outcome<std::optional<PlayerPaymentMethodData>> stored = storage::firstOf<PlayerPaymentMethodData>(inserted,
                                                                                                                  [](const auto& row)
                                                                                                                  {
                                                                                                                    return storage::paymentMethodOf(row);
                                                                                                                  });
  if (!stored.ok())
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::fail(*stored.failure);
  }
  if (!*stored.value)
  {
    return boxpp::Outcome<PlayerPaymentMethodData>::fail(internal("player_payment_method insert returned no row"));
  }
  return boxpp::Outcome<PlayerPaymentMethodData>::of(**stored.value);
}

} // namespace

BillingTx::BillingTx(sqlpp::postgresql::connection& connection) noexcept : connection_(connection)
{
}

boxpp::Outcome<PaymentTransactionData> BillingTx::appendRow(const NewPaymentTransactionData& row) noexcept
{
  return storage::run<PaymentTransactionData>(
    [this, &row]()
    {
      const db::billing::PaymentTransaction table{};
      auto inserted = connection_(
        sqlpp::postgresql::insert_into(table)
          .set(table.uuid     = row.uuid().value(),
               table.playerId = static_cast<std::int64_t>(row.player_id().value()),
               table.typeId   = storage::enumColumn(row.type_id()),
               table.resolutionId =
                 row.resolution_id() ? sqlpp::value_or_null(storage::enumColumn(*row.resolution_id())) : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.moneyTypeId           = storage::enumColumn(row.money_type_id()),
               table.currencyId            = storage::enumColumn(row.currency_id()),
               table.amount                = row.amount().value(),
               table.fee                   = row.fee().value(),
               table.countryTax            = row.country_tax().value(),
               table.pspId                 = storage::enumColumn(row.psp_id()),
               table.playerPaymentMethodId = row.player_payment_method_id() ? sqlpp::value_or_null(row.player_payment_method_id()->value())
                                                                            : sqlpp::value_or_null<sqlpp::integer>(sqlpp::null),
               table.pspTransactionId =
                 row.psp_transaction_id() ? sqlpp::value_or_null(row.psp_transaction_id()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.requestToPsp = row.request_to_psp() ? sqlpp::value_or_null(row.request_to_psp()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.pspResponse  = row.psp_response() ? sqlpp::value_or_null(row.psp_response()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
               table.commentary   = row.commentary() ? sqlpp::value_or_null(row.commentary()->value()) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null))
          .returning(sqlpp::all_of(table)));
      const boxpp::Outcome<std::optional<PaymentTransactionData>> stored = firstPaymentOf(inserted);
      if (!stored.ok())
      {
        return boxpp::Outcome<PaymentTransactionData>::fail(*stored.failure);
      }
      if (!*stored.value)
      {
        return boxpp::Outcome<PaymentTransactionData>::fail(internal("payment_transaction insert returned no row"));
      }
      return boxpp::Outcome<PaymentTransactionData>::of(**stored.value);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::latestRow(const boxpp::Uuid& uuid) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.desc()).limit(1U));
      return firstPaymentOf(result);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::latestRowLocked(const boxpp::Uuid& uuid) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      // Every row of the uuid, locked; the latest is the last one.
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()).for_update());
      boxpp::Outcome<std::vector<PaymentTransactionData>> rows = paymentsOf(result);
      if (!rows.ok())
      {
        return boxpp::Outcome<std::optional<PaymentTransactionData>>::fail(*rows.failure);
      }
      if (rows.value->empty())
      {
        return boxpp::Outcome<std::optional<PaymentTransactionData>>::of(std::nullopt);
      }
      return boxpp::Outcome<std::optional<PaymentTransactionData>>::of(rows.value->back());
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::latestRowByPspTxId(const billing_api::PspTxId& pspTxId) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &pspTxId]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspTransactionId == std::string(pspTxId.value())).order_by(table.id.desc()).limit(1U));
      return firstPaymentOf(result);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingTx::history(const boxpp::Uuid& uuid) noexcept
{
  return storage::run<std::vector<PaymentTransactionData>>(
    [this, &uuid]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.uuid == uuid.value()).order_by(table.id.asc()));
      return paymentsOf(result);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::rowById(const billing_api::PaymentTransactionRowId& id) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &id]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
      return firstPaymentOf(result);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &uuid, type]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.uuid == uuid.value() && table.typeId == storage::enumColumn(type))
                                  .order_by(table.id.asc())
                                  .limit(1U));
      return firstPaymentOf(result);
    });
}

boxpp::Outcome<std::optional<PaymentTransactionData>> BillingTx::latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept
{
  return storage::run<std::optional<PaymentTransactionData>>(
    [this, &uuid, type]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.uuid == uuid.value() && table.typeId == storage::enumColumn(type))
                                  .order_by(table.id.desc())
                                  .limit(1U));
      return firstPaymentOf(result);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingTx::playerRows(const billing_api::PlayerId& player,
                                                                          const std::vector<billing_api::TransactionType>& types,
                                                                          std::optional<std::chrono::system_clock::time_point> since) noexcept
{
  return storage::run<std::vector<PaymentTransactionData>>(
    [this, &player, &types, since]()
    {
      const db::billing::PaymentTransaction table{};
      const std::vector<std::int64_t> ids              = storage::typeIds(types);
      const std::chrono::system_clock::time_point from = since.value_or(std::chrono::system_clock::time_point{});
      auto result =
        connection_(sqlpp::select(sqlpp::all_of(table))
                      .from(table)
                      .where(table.playerId == static_cast<std::int64_t>(player.value()) && table.typeId.in(sqlpp::value_list(ids)) && table.createdAt >= from)
                      .order_by(table.id.desc()));
      return paymentsOf(result);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingTx::allPlayerRows(const billing_api::PlayerId& player) noexcept
{
  return storage::run<std::vector<PaymentTransactionData>>(
    [this, &player]()
    {
      const db::billing::PaymentTransaction table{};
      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.playerId == static_cast<std::int64_t>(player.value())).order_by(table.id.asc()));
      return paymentsOf(result);
    });
}

boxpp::Outcome<std::uint64_t> BillingTx::setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept
{
  return storage::run<std::uint64_t>(
    [this, &uuid, &receipt]()
    {
      const db::billing::PaymentTransaction table{};
      const std::uint64_t updated = connection_(sqlpp::update(table).set(table.fiscalReceiptId = receipt.value()).where(table.uuid == uuid.value()));
      return boxpp::Outcome<std::uint64_t>::of(updated);
    });
}

boxpp::Outcome<std::vector<PaymentTransactionData>> BillingTx::latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) noexcept
{
  return storage::run<std::vector<PaymentTransactionData>>(
    [this, &types]()
    {
      const db::billing::PaymentTransaction table{};
      const db::billing::PaymentTransaction later{};
      const std::vector<std::int64_t> ids = storage::typeIds(types);
      // The rows that have no later row of the same uuid, of the given types.
      const auto newer = later.as(sqlpp::alias::a);
      auto result      = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.typeId.in(sqlpp::value_list(ids)) &&
                                         !sqlpp::exists(sqlpp::select(newer.id).from(newer).where(newer.uuid == table.uuid && newer.id > table.id)))
                                  .order_by(table.id.asc()));
      return paymentsOf(result);
    });
}

std::optional<boxpp::Failure> BillingTx::lockPlayerDeposits(const billing_api::PlayerId& player) noexcept
{
  return execute("SELECT pg_advisory_xact_lock(hashtextextended('billing-deposit-" + std::to_string(player.value()) + "', 0))");
}

boxpp::Outcome<billing_api::OutboxRowId> BillingTx::addLedgerPosting(const NewLedgerPostingData& posting) noexcept
{
  return storage::run<billing_api::OutboxRowId>(
    [this, &posting]()
    {
      const db::billing::LedgerPosting table{};
      auto inserted = connection_(sqlpp::postgresql::insert_into(table)
                                    .set(table.transactionUuid = posting.transaction_uuid().value(),
                                         table.call            = billing_api::toStringStd(posting.call()),
                                         table.body            = posting.body().value(),
                                         table.status          = billing_api::toStringStd(billing_api::OutboxStatus::Pending))
                                    .returning(table.id));
      for (const auto& row : inserted)
      {
        const std::optional<billing_api::OutboxRowId> id = storage::strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
        if (id)
        {
          return boxpp::Outcome<billing_api::OutboxRowId>::of(*id);
        }
      }
      return boxpp::Outcome<billing_api::OutboxRowId>::fail(internal("ledger_posting insert returned no id"));
    });
}

boxpp::Outcome<std::optional<LedgerPostingData>> BillingTx::ledgerPostingLocked(const billing_api::OutboxRowId& id) noexcept
{
  return storage::run<std::optional<LedgerPostingData>>(
    [this, &id]()
    {
      const db::billing::LedgerPosting table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()).for_update());
      for (const auto& row : result)
      {
        boxpp::Outcome<LedgerPostingData> posting = storage::ledgerPostingOf(row);
        if (!posting.ok())
        {
          return boxpp::Outcome<std::optional<LedgerPostingData>>::fail(*posting.failure);
        }
        return boxpp::Outcome<std::optional<LedgerPostingData>>::of(std::move(*posting.value));
      }
      return boxpp::Outcome<std::optional<LedgerPostingData>>::of(std::nullopt);
    });
}

boxpp::Outcome<std::vector<LedgerPostingData>> BillingTx::pendingLedgerPostings(std::uint32_t limit) noexcept
{
  return storage::run<std::vector<LedgerPostingData>>(
    [this, limit]()
    {
      // sqlpp11 has FOR UPDATE but not SKIP LOCKED: the ids come from raw SQL, the rows from sqlpp11.
      const db::billing::LedgerPosting table{};
      auto ids = connection_(sqlpp::custom_query(sqlpp::verbatim("SELECT id FROM ledger_posting WHERE status = 'Pending' ORDER BY id LIMIT " +
                                                                 std::to_string(limit) + " FOR UPDATE SKIP LOCKED"))
                               .with_result_type_of(sqlpp::select(table.id).from(table).unconditionally()));
      std::vector<std::int64_t> locked;
      for (const auto& row : ids)
      {
        locked.push_back(row.id.value());
      }
      std::vector<LedgerPostingData> postings;
      if (locked.empty())
      {
        return boxpp::Outcome<std::vector<LedgerPostingData>>::of(std::move(postings));
      }
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id.in(sqlpp::value_list(locked))).order_by(table.id.asc()));
      for (const auto& row : result)
      {
        boxpp::Outcome<LedgerPostingData> posting = storage::ledgerPostingOf(row);
        if (!posting.ok())
        {
          return boxpp::Outcome<std::vector<LedgerPostingData>>::fail(*posting.failure);
        }
        postings.push_back(std::move(*posting.value));
      }
      return boxpp::Outcome<std::vector<LedgerPostingData>>::of(std::move(postings));
    });
}

std::optional<boxpp::Failure>
BillingTx::markLedgerPosting(const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept
{
  return storage::guarded(
    [this, &id, status, &error]() -> std::optional<boxpp::Failure>
    {
      const db::billing::LedgerPosting table{};
      if (status == billing_api::OutboxStatus::Pending)
      {
        connection_(sqlpp::update(table).set(table.attempts = table.attempts + 1, table.lastError = storage::errorColumn(error)).where(table.id == id.value()));
        return std::nullopt;
      }
      connection_(sqlpp::update(table)
                    .set(table.status    = billing_api::toStringStd(status),
                         table.attempts  = table.attempts + 1,
                         table.lastError = storage::errorColumn(error),
                         table.postedAt  = std::chrono::system_clock::now())
                    .where(table.id == id.value()));
      return std::nullopt;
    });
}

boxpp::Outcome<std::vector<billing_api::OutboxRowId>> BillingTx::pendingLedgerPostingIds(const boxpp::Uuid& transactionUuid) noexcept
{
  return storage::run<std::vector<billing_api::OutboxRowId>>(
    [this, &transactionUuid]()
    {
      const db::billing::LedgerPosting table{};
      auto result =
        connection_(sqlpp::select(table.id)
                      .from(table)
                      .where(table.transactionUuid == transactionUuid.value() && table.status == billing_api::toStringStd(billing_api::OutboxStatus::Pending))
                      .order_by(table.id.asc()));
      std::vector<billing_api::OutboxRowId> ids;
      for (const auto& row : result)
      {
        const std::optional<billing_api::OutboxRowId> id = storage::strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
        if (id)
        {
          ids.push_back(*id);
        }
      }
      return boxpp::Outcome<std::vector<billing_api::OutboxRowId>>::of(std::move(ids));
    });
}

boxpp::Outcome<billing_api::OutboxRowId> BillingTx::addEvent(const NewEventOutboxData& event) noexcept
{
  return storage::run<billing_api::OutboxRowId>(
    [this, &event]()
    {
      const db::billing::EventOutbox table{};
      auto inserted = connection_(sqlpp::postgresql::insert_into(table)
                                    .set(table.routingKey = event.routing_key().value(),
                                         table.payload    = event.payload().value(),
                                         table.status     = billing_api::toStringStd(billing_api::OutboxStatus::Pending))
                                    .returning(table.id));
      for (const auto& row : inserted)
      {
        const std::optional<billing_api::OutboxRowId> id = storage::strongFromColumn<billing_api::OutboxRowId>(static_cast<std::int64_t>(row.id.value()));
        if (id)
        {
          return boxpp::Outcome<billing_api::OutboxRowId>::of(*id);
        }
      }
      return boxpp::Outcome<billing_api::OutboxRowId>::fail(internal("event_outbox insert returned no id"));
    });
}

boxpp::Outcome<std::vector<EventOutboxData>> BillingTx::pendingEvents(std::uint32_t limit) noexcept
{
  return storage::run<std::vector<EventOutboxData>>(
    [this, limit]()
    {
      const db::billing::EventOutbox table{};
      auto ids = connection_(sqlpp::custom_query(sqlpp::verbatim("SELECT id FROM event_outbox WHERE status = 'Pending' ORDER BY id LIMIT " +
                                                                 std::to_string(limit) + " FOR UPDATE SKIP LOCKED"))
                               .with_result_type_of(sqlpp::select(table.id).from(table).unconditionally()));
      std::vector<std::int64_t> locked;
      for (const auto& row : ids)
      {
        locked.push_back(row.id.value());
      }
      std::vector<EventOutboxData> events;
      if (locked.empty())
      {
        return boxpp::Outcome<std::vector<EventOutboxData>>::of(std::move(events));
      }
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id.in(sqlpp::value_list(locked))).order_by(table.id.asc()));
      for (const auto& row : result)
      {
        boxpp::Outcome<EventOutboxData> event = storage::eventOutboxOf(row);
        if (!event.ok())
        {
          return boxpp::Outcome<std::vector<EventOutboxData>>::fail(*event.failure);
        }
        events.push_back(std::move(*event.value));
      }
      return boxpp::Outcome<std::vector<EventOutboxData>>::of(std::move(events));
    });
}

std::optional<boxpp::Failure>
BillingTx::markEvent(const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept
{
  return storage::guarded(
    [this, &id, status, &error]() -> std::optional<boxpp::Failure>
    {
      const db::billing::EventOutbox table{};
      connection_(sqlpp::update(table)
                    .set(table.status = billing_api::toStringStd(status), table.attempts = table.attempts + 1, table.lastError = storage::errorColumn(error))
                    .where(table.id == id.value()));
      return std::nullopt;
    });
}

boxpp::Outcome<std::optional<PspData>> BillingTx::psp(billing_api::PspId id) noexcept
{
  return storage::run<std::optional<PspData>>(
    [this, id]()
    {
      const db::billing::Psp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == storage::enumColumn(id)));
      return storage::firstOf<PspData>(result,
                                       [](const auto& row)
                                       {
                                         return storage::pspOf(row);
                                       });
    });
}

boxpp::Outcome<std::vector<PspData>> BillingTx::psps() noexcept
{
  return storage::run<std::vector<PspData>>(
    [this]()
    {
      const db::billing::Psp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).unconditionally().order_by(table.id.asc()));
      return storage::allOf<PspData>(result,
                                     [](const auto& row)
                                     {
                                       return storage::pspOf(row);
                                     });
    });
}

boxpp::Outcome<std::optional<PspHintsData>> BillingTx::hints(billing_api::PspId id, billing_api::Currency currency) noexcept
{
  return storage::run<std::optional<PspHintsData>>(
    [this, id, currency]()
    {
      const db::billing::HintsPerCurrencyPerPsp table{};
      auto result = connection_(
        sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == storage::enumColumn(id) && table.currencyId == storage::enumColumn(currency)));
      return storage::firstOf<PspHintsData>(result,
                                            [](const auto& row)
                                            {
                                              return storage::pspHintsOf(row);
                                            });
    });
}

boxpp::Outcome<std::vector<PspHintsData>> BillingTx::hintsOf(billing_api::PspId id) noexcept
{
  return storage::run<std::vector<PspHintsData>>(
    [this, id]()
    {
      const db::billing::HintsPerCurrencyPerPsp table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.pspId == storage::enumColumn(id)).order_by(table.currencyId.asc()));
      return storage::allOf<PspHintsData>(result,
                                          [](const auto& row)
                                          {
                                            return storage::pspHintsOf(row);
                                          });
    });
}

boxpp::Outcome<std::vector<PspHintsData>> BillingTx::visibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept
{
  return storage::run<std::vector<PspHintsData>>(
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
      auto allowed    = sqlpp::exists(
        sqlpp::select(perPlayer.pspId).from(perPlayer).where(perPlayer.pspId == psp.id && perPlayer.playerId == playerId && perPlayer.archivedAt.is_null()));
      // TODO(billing): today's query has no ORDER BY (GE:178-199); here the rows come by provider and currency.
      auto result = connection_(sqlpp::select(sqlpp::all_of(hints))
                                  .from(psp.join(perCountry)
                                          .on(perCountry.countryId == countryId && perCountry.pspId == psp.id && perCountry.archivedAt.is_null())
                                          .join(hints)
                                          .on(hints.pspId == psp.id))
                                  .where(psp.active == true && psp.archivedAt.is_null() && (!restricted || allowed))
                                  .order_by(hints.pspId.asc(), hints.currencyId.asc()));
      return storage::allOf<PspHintsData>(result,
                                          [](const auto& row)
                                          {
                                            return storage::pspHintsOf(row);
                                          });
    });
}

boxpp::Outcome<std::vector<CountryTaxData>> BillingTx::countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) noexcept
{
  return storage::run<std::vector<CountryTaxData>>(
    [this, id, &country]()
    {
      const db::billing::PspPerCountry perCountry{};
      const db::billing::Psp psp{};
      const db::billing::CountryTax tax{};
      const std::int64_t countryId = static_cast<std::int64_t>(country.value());
      // TODO(billing): today's query (PPM:146-169) doesn't look at the per-country row's archived_at; kept.
      auto result = connection_(sqlpp::select(sqlpp::all_of(tax))
                                  .from(perCountry.join(psp)
                                          .on(psp.id == perCountry.pspId && psp.id == storage::enumColumn(id))
                                          .join(tax)
                                          .on(tax.countryId == perCountry.countryId && tax.currencyId == psp.currencyId && tax.archivedAt.is_null()))
                                  .where(perCountry.pspId == storage::enumColumn(id) && perCountry.countryId == countryId)
                                  .order_by(tax.taxTypeId.asc()));
      return storage::allOf<CountryTaxData>(result,
                                            [](const auto& row)
                                            {
                                              return storage::countryTaxOf(row);
                                            });
    });
}

std::optional<boxpp::Failure> BillingTx::addPsp(const PspCreate& psp) noexcept
{
  return storage::guarded(
    [this, &psp]() -> std::optional<boxpp::Failure>
    {
      // The id is the PspId (today's AUTO_INCREMENT had to happen to equal it, GE:51-57). sqlpp11's
      // table takes `id` as generated by the database, so this insert is written out, its values escaped by sqlpp11.
      const std::string exposure = psp.exposure_rule_applies() ? "TRUE" : "FALSE";
      connection_.execute(
        sqlpp::custom_query(sqlpp::verbatim("INSERT INTO psp (id, name, currency_id, logo_url, exposure_rule_applies, active, updated_at) VALUES ("),
                            sqlpp::value(storage::enumColumn(psp.id())),
                            sqlpp::verbatim(","),
                            sqlpp::value(std::string(psp.name().value())),
                            sqlpp::verbatim(","),
                            sqlpp::value(storage::enumColumn(psp.currency_id())),
                            sqlpp::verbatim(","),
                            psp.logo_url() ? sqlpp::value_or_null(std::string(psp.logo_url()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
                            sqlpp::verbatim("," + exposure + ", TRUE, now())")));
      const db::billing::HintsPerCurrencyPerPsp hints{};
      connection_(sqlpp::insert_into(hints).set(hints.pspId             = storage::enumColumn(psp.id()),
                                                hints.currencyId        = storage::enumColumn(psp.currency_id()),
                                                hints.minDeposit        = psp.min_deposit().value(),
                                                hints.maxDeposit        = psp.max_deposit().value(),
                                                hints.defaultDeposit    = psp.default_deposit().value(),
                                                hints.depositHints      = storage::centsArrayText(psp.deposit_hints()),
                                                hints.withdrawalSteps   = storage::centsArrayText(psp.withdrawal_steps()),
                                                hints.maxWithdrawal     = psp.max_withdrawal().value(),
                                                hints.defaultWithdrawal = psp.default_withdrawal().value(),
                                                hints.withdrawalHints   = storage::centsArrayText(psp.withdrawal_hints())));
      return std::nullopt;
    });
}

std::optional<boxpp::Failure> BillingTx::updatePsp(const PspUpdate& update) noexcept
{
  const boxpp::Outcome<std::optional<PspData>> current = psp(update.id());
  if (!current.ok())
  {
    return current.failure;
  }
  const boxpp::Outcome<std::vector<PspHintsData>> rows = hintsOf(update.id());
  if (!rows.ok())
  {
    return rows.failure;
  }
  const PspHintsData* const first = boxpp::firstOf(*rows.value);
  if (!*current.value || !first)
  {
    return internal("payment provider " + billing_api::toStringStd(update.id()) + " has no row or no hints row to update");
  }
  const PspData& was = **current.value;
  // Today's new hints row takes the body's currency, else the first joined hints row's (GE:121).
  const billing_api::Currency hintsCurrency = update.currency_id().value_or(first->currency_id());
  const PspHintsData* base                  = first;
  for (const PspHintsData& row : *rows.value)
  {
    if (row.currency_id() == hintsCurrency)
    {
      base = &row;
    }
  }
  const bool hasTargetRow = base->currency_id() == hintsCurrency;
  return storage::guarded(
    [this, &update, &was, base, hintsCurrency, hasTargetRow]() -> std::optional<boxpp::Failure>
    {
      const db::billing::Psp table{};
      const std::optional<billing_api::Url> logo = update.logo_url() ? update.logo_url() : was.logo_url();
      connection_(sqlpp::update(table)
                    .set(table.name                = std::string(update.name().value_or(was.name()).value()),
                         table.currencyId          = storage::enumColumn(update.currency_id().value_or(was.currency_id())),
                         table.logoUrl             = logo ? sqlpp::value_or_null(std::string(logo->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
                         table.exposureRuleApplies = update.exposure_rule_applies().value_or(was.exposure_rule_applies()),
                         table.updatedAt           = storage::microsecondsNow())
                    .where(table.id == storage::enumColumn(update.id())));
      const db::billing::HintsPerCurrencyPerPsp hints{};
      const std::int64_t minDeposit        = update.min_deposit().value_or(base->min_deposit()).value();
      const std::int64_t maxDeposit        = update.max_deposit().value_or(base->max_deposit()).value();
      const std::int64_t defaultDeposit    = update.default_deposit().value_or(base->default_deposit()).value();
      const std::string depositHints       = storage::centsArrayText(update.deposit_hints().value_or(base->deposit_hints()));
      const std::string withdrawalSteps    = storage::centsArrayText(update.withdrawal_steps().value_or(base->withdrawal_steps()));
      const std::int64_t maxWithdrawal     = update.max_withdrawal().value_or(base->max_withdrawal()).value();
      const std::int64_t defaultWithdrawal = update.default_withdrawal().value_or(base->default_withdrawal()).value();
      const std::string withdrawalHints    = storage::centsArrayText(update.withdrawal_hints().value_or(base->withdrawal_hints()));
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
                      .where(hints.pspId == storage::enumColumn(update.id()) && hints.currencyId == storage::enumColumn(hintsCurrency)));
        return std::nullopt;
      }
      connection_(sqlpp::insert_into(hints).set(hints.pspId             = storage::enumColumn(update.id()),
                                                hints.currencyId        = storage::enumColumn(hintsCurrency),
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

boxpp::Outcome<std::optional<PlayerPaymentMethodData>> BillingTx::paymentMethod(const billing_api::PlayerPaymentMethodId& id) noexcept
{
  return storage::run<std::optional<PlayerPaymentMethodData>>(
    [this, &id]()
    {
      const db::billing::PlayerPaymentMethod table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table)).from(table).where(table.id == id.value()));
      return storage::firstOf<PlayerPaymentMethodData>(result,
                                                       [](const auto& row)
                                                       {
                                                         return storage::paymentMethodOf(row);
                                                       });
    });
}

boxpp::Outcome<std::vector<PlayerPaymentMethodData>> BillingTx::paymentMethods(const billing_api::PlayerId& player) noexcept
{
  return storage::run<std::vector<PlayerPaymentMethodData>>(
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
                                                       return storage::paymentMethodOf(row);
                                                     });
    });
}

boxpp::Outcome<PlayerPaymentMethodData> BillingTx::savePaymentMethod(const NewPlayerPaymentMethodData& method) noexcept
{
  return storage::run<PlayerPaymentMethodData>(
    [this, &method]()
    {
      const db::billing::PlayerPaymentMethod table{};
      const std::string account = method.payment_account() ? std::string(method.payment_account()->value()) : std::string();
      // TODO(billing): two concurrent saves of one new account both miss the select and the second insert breaks
      // the unique key (an Internal failure); today's code swallowed that error (PPM:171-204).
      auto found = connection_(sqlpp::select(sqlpp::all_of(table))
                                 .from(table)
                                 .where(table.playerId == static_cast<std::int64_t>(method.player_id().value()) &&
                                        table.pspId == storage::enumColumn(method.psp_id()) && table.paymentAccount == account)
                                 .order_by(table.id.asc())
                                 .limit(1U));
      return foundOrInserted(connection_, found, method);
    });
}

boxpp::Outcome<PlayerPaymentMethodData> BillingTx::savePaymentMethodByData(const NewPlayerPaymentMethodData& method) noexcept
{
  return storage::run<PlayerPaymentMethodData>(
    [this, &method]()
    {
      const db::billing::PlayerPaymentMethod table{};
      auto found = connection_(sqlpp::select(sqlpp::all_of(table))
                                 .from(table)
                                 .where(table.playerId == static_cast<std::int64_t>(method.player_id().value()) &&
                                        table.pspId == storage::enumColumn(method.psp_id()) && table.data == std::string(method.data().value()))
                                 .order_by(table.id.asc())
                                 .limit(1U));
      return foundOrInserted(connection_, found, method);
    });
}

boxpp::Outcome<std::vector<KycCardData>> BillingTx::kycCards(const billing_api::PlayerId& player) noexcept
{
  return storage::run<std::vector<KycCardData>>(
    [this, &player]()
    {
      const db::billing::KycAmlCard table{};
      auto result = connection_(sqlpp::select(sqlpp::all_of(table))
                                  .from(table)
                                  .where(table.playerId == static_cast<std::int64_t>(player.value()))
                                  .order_by(table.createdAt.asc(), table.verificationId.asc()));
      return storage::allOf<KycCardData>(result,
                                         [](const auto& row)
                                         {
                                           return storage::kycCardOf(row);
                                         });
    });
}

std::optional<boxpp::Failure> BillingTx::saveKycCard(const KycCardData& card) noexcept
{
  return storage::guarded(
    [this, &card]() -> std::optional<boxpp::Failure>
    {
      const db::billing::KycAmlCard table{};
      connection_(sqlpp::insert_into(table).set(
        table.verificationId = std::string(card.verification_id().value()),
        table.playerId       = static_cast<std::int64_t>(card.player_id().value()),
        table.cardMask       = card.card_mask() ? sqlpp::value_or_null(std::string(card.card_mask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.ibanMask       = card.iban_mask() ? sqlpp::value_or_null(std::string(card.iban_mask()->value())) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null),
        table.createdAt      = std::chrono::time_point_cast<std::chrono::microseconds>(card.created_at())));
      return std::nullopt;
    });
}

std::optional<boxpp::Failure> BillingTx::execute(const std::string& sql) noexcept
{
  return storage::guarded(
    [this, &sql]() -> std::optional<boxpp::Failure>
    {
      connection_.execute(sql);
      return std::nullopt;
    });
}

} // namespace billing
