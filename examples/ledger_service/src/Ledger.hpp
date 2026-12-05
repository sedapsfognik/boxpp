#pragma once

// The ledger inside the service: the engine (ledger/), built in onInit() over boxpp's pool for the
// `ledger` PostgreSQL database, and what every handler shares — the currency mapping, account
// labels, and the one place a posting's outcome becomes an HTTP or RabbitMQ answer.

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/models/AccountBalanceValidator.hpp"
#include "generated/cpp/models/ReceiptValidator.hpp"
#include "generated/cpp/models/rmq/EntryPostedValidator.hpp"
#include "generated/cpp/service/LedgerService/LedgerService.hpp"

#include "ledger/engine/ledger.h"
#include "ledger/storage/postgres_storage.h"
#include "ledger/templates/common.h"

#include <boxpp/service/HttpResult.hpp>
#include <boxpp/service/RmqResult.hpp>

#include <functional>
#include <optional>
#include <string>

namespace ledger_service
{

// The reason of every posting this service makes. In production these are the platform's reason
// codes (UpdateBalanceReason); the catalog accepts any until the reason → template table is signed off.
namespace reason
{
inline constexpr ledger::ReasonCode Deposit    = 1;
inline constexpr ledger::ReasonCode Withdrawal = 2;
inline constexpr ledger::ReasonCode Transfer   = 3;
inline constexpr ledger::ReasonCode Adjustment = 4;
inline constexpr ledger::ReasonCode Reversal   = 5;
} // namespace reason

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

// Real money in an ISO 4217 currency.
ledger::Unit unitOf(ledger_api::Currency currency);
// "player_available/42/EUR", "provider_clearing/0/EUR/stripe".
std::string accountLabel(const ledger::AccountKey& key);
std::string accountTypeCode(ledger::AccountTypeId type);

ledger::templates::Meta meta(ledger::ReasonCode reason, std::optional<std::string> actor = std::nullopt,
                             std::optional<std::string> comment = std::nullopt);

// Posts and answers over HTTP: 200 with a Receipt (posted / already_posted), 409 for an idempotency
// conflict, 422 when the ledger refuses (insufficient funds, closed account, failed precondition),
// 400 for an invalid request, 503 when the database is busy or down.
boxpp::HttpResult<Receipt> answer(const std::function<ledger::PostOutcome()>& post);

// Posts and answers over RabbitMQ: an EntryPosted to publish, or an error (the message is nacked,
// not requeued: a refused payment event needs a person, not a retry loop).
boxpp::RmqResult<EntryPosted> published(const std::function<ledger::PostOutcome()>& post, const std::string& idempotencyKey);

} // namespace ledger_service
