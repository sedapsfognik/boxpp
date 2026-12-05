#pragma once

// The ledger inside the service: the engine (ledger/), built in onInit() over boxpp's pool for the
// `ledger` PostgreSQL database, and what every handler shares — units, providers and accounts as
// the protocol's enums, and the one place a posting's outcome becomes an HTTP or RabbitMQ answer.

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/AccountBalanceValidator.hpp"
#include "generated/cpp/models/AccountValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/service/LedgerService/LedgerService.hpp"

#include "ledger/engine/ledger.h"
#include "ledger/storage/postgres_storage.h"
#include "ledger/templates/casino.h"
#include "ledger/templates/common.h"

#include <boxpp/service/HttpResult.hpp>
#include <boxpp/service/RmqResult.hpp>

#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ledger_service
{

// The name every journal entry carries as its `service`.
inline constexpr const char* kServiceName = "ledger_service";

// onInit(): the engine over the `ledger` database. Refuses (false) when the database's catalog
// tables differ from the C++ chart — a posting would otherwise use ids the database disagrees on.
bool start(LedgerService& service);
// onShutdown().
void stop();

ledger::Ledger& engine();
const ledger::Catalog& catalog();
ledger::pg::PostgresStorage& storage();

// Money in a currency (real money unless `moneyType` says otherwise); the enum's number is the ISO
// 4217 code the ledger stores.
ledger::Unit unitOf(ledger_api::Currency currency, std::optional<ledger_api::MoneyType> moneyType = std::nullopt);
// A tournament's chips, counted per currency (the platform's TournamentChips money type).
ledger::Unit chipsOf(ledger_api::Currency currency);
// A provider's clearing account ref: its name ("Skrill").
std::string providerRef(ledger_api::PaymentProvider provider);
// The API's view of a ledger account key: its type, owner, unit and ref as numbers and enums.
// nullptr only if the ledger holds a type or money type the protocol enums don't know (the chart
// generates them, so that means a stale build).
std::shared_ptr<Account> accountOf(const ledger::AccountKey& key);

// The platform's reason, as the ledger stores it (its number).
ledger::templates::Meta meta(ledger_api::UpdateBalanceReason reason, std::optional<std::string> actor = std::nullopt,
                             std::optional<std::string> comment = std::nullopt);

// A posting's outcome as an HTTP answer: 200 with a Receipt (Posted / AlreadyPosted), 409 for an
// idempotency conflict, 422 when the ledger refuses (insufficient funds, closed account, failed
// precondition), 400 for an invalid request, 503 when the database is down or busy (Unavailable).
// NothingToPost is a 200 too (a Receipt with no entry): the request was fine, nothing moved.
boxpp::HttpResult<Receipt> answer(const ledger::PostOutcome& out);
// A template that checks what the model can't (a hand's results must sum to zero): 400 with its
// error, else the posting's answer.
boxpp::HttpResult<Receipt> answer(const ledger::templates::Result<ledger::JournalEntrySpec>& spec);

// The legs of the casino callbacks a rollback names (their entries are found by the callback id
// link). `missing` is the first id no entry has.
struct CasinoLegs
{
  std::vector<ledger::templates::casino::RolledBack> legs;
  std::string missing;
};
CasinoLegs casinoLegs(const std::vector<std::string>& callbackIds);

// A flat JSON object of strings, for an entry's metadata.
std::string jsonObject(std::initializer_list<std::pair<const char*, std::string>> fields);

// A posting's outcome as a RabbitMQ answer: an EntryPosted to publish; a refused event is nacked
// (it needs a person, not a retry loop); an Unavailable one is requeued (postings are idempotent,
// so it is safe to deliver again).
boxpp::RmqResult<EntryPosted> published(const ledger::PostOutcome& out, const std::string& idempotencyKey);

} // namespace ledger_service
