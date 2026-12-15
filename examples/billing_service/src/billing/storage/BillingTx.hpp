#pragma once

#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/OutboxStatus.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/requests/PspCreate.hpp"
#include "generated/cpp/models/requests/PspUpdate.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/EventOutboxData.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/LedgerPostingData.hpp"
#include "generated/cpp/models/storage/NewEventOutboxData.hpp"
#include "generated/cpp/models/storage/NewLedgerPostingData.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/FiscalReceiptId.hpp"
#include "generated/cpp/types/OutboxRowId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/types/Uuid.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace billing
{

/// One PostgreSQL connection of the `billing` database, borrowed for one unit of work: inside a
/// transaction when BillingStorage::write() runs it, on its own when read() does. Its members are
/// every query billing makes (BillingStorage's reads run them too): the locks, the appends, the
/// outbox writes and the reads that must see the transaction. Each takes and returns generated models
/// (`…Data`, the requests), strong types and enums; no row, SQL or sqlpp11 type leaves it, and nothing
/// throws: sqlpp11 is caught inside (boxpp::SqlTransaction's run() and guarded()), its failure a boxpp::Failure.
class BillingTx
{
public:
  // payment_transaction: the payments' history. A deposit or a withdrawal is a uuid with append-only
  // rows; its status is the latest row's type (today's `transaction`, payments only).

  /// Appends a status row and returns it as stored (its id and time).
  boxpp::Outcome<PaymentTransactionData> appendRow(const NewPaymentTransactionData& row) noexcept;

  /// The uuid's latest row, std::nullopt when it has none.
  boxpp::Outcome<std::optional<PaymentTransactionData>> latestRow(const boxpp::Uuid& uuid) noexcept;

  /// The same, with every row of the uuid locked until the transaction ends (SELECT … FOR UPDATE), so
  /// two webhooks or a webhook and a manager can't both act on the same status: whoever comes second
  /// sees the first one's row. TODO(billing): today's code reads without a lock (bug B9); this is the
  /// one behaviour change of the storage, and it only serialises what was a race.
  boxpp::Outcome<std::optional<PaymentTransactionData>> latestRowLocked(const boxpp::Uuid& uuid) noexcept;

  /// The latest row carrying the provider's own id (any provider), unlocked: how a webhook that names only
  /// the provider's id finds its payment (P2Pay's searchRequestId). Lock the payment after with
  /// latestRowLocked.
  boxpp::Outcome<std::optional<PaymentTransactionData>> latestRowByPspTxId(const billing_api::PspTxId& pspTxId) noexcept;

  /// Every row of the uuid, oldest first.
  boxpp::Outcome<std::vector<PaymentTransactionData>> history(const boxpp::Uuid& uuid) noexcept;

  /// One row by its id.
  boxpp::Outcome<std::optional<PaymentTransactionData>> rowById(const billing_api::PaymentTransactionRowId& id) noexcept;

  /// The uuid's first row of `type` (the original request), std::nullopt when it has none.
  boxpp::Outcome<std::optional<PaymentTransactionData>> firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

  /// The uuid's latest row of `type`.
  boxpp::Outcome<std::optional<PaymentTransactionData>> latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

  /// Every row of a player with one of `types`, created at or after `since` (all when empty), newest first.
  boxpp::Outcome<std::vector<PaymentTransactionData>> playerRows(const billing_api::PlayerId& player,
                                                                 const std::vector<billing_api::TransactionType>& types,
                                                                 std::optional<std::chrono::system_clock::time_point> since) noexcept;

  /// Every player row (all their payments), oldest first: reports group them by uuid.
  boxpp::Outcome<std::vector<PaymentTransactionData>> allPlayerRows(const billing_api::PlayerId& player) noexcept;

  /// Names a payment's fiscal receipt on every row of its uuid; how many rows it set.
  boxpp::Outcome<std::uint64_t> setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept;

  /// The latest rows, one per uuid, of every payment whose latest row has one of `types` (the pending
  /// deposits of the global limits, the withdrawals waiting for approval).
  boxpp::Outcome<std::vector<PaymentTransactionData>> latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) noexcept;

  /// Serialises the deposit requests of one player until the transaction ends, so two of them can't both
  /// pass the global limits (today: SELECT player … FOR UPDATE, DA:51-59). TODO(billing): billing has no
  /// player row; a transaction-scoped advisory lock on the player stands for it.
  std::optional<boxpp::Failure> lockPlayerDeposits(const billing_api::PlayerId& player) noexcept;

  // ledger_posting and event_outbox: what billing owes the ledger and RabbitMQ, written in the same
  // transaction as the status row that causes it (docs/DESIGN.md §5).

  boxpp::Outcome<billing_api::OutboxRowId> addLedgerPosting(const NewLedgerPostingData& posting) noexcept;

  /// One posting by id, locked for its delivery (the handler that wrote it posts it right after).
  boxpp::Outcome<std::optional<LedgerPostingData>> ledgerPostingLocked(const billing_api::OutboxRowId& id) noexcept;

  /// Up to `limit` pending postings, oldest first, locked and skipped by every other worker (FOR UPDATE
  /// SKIP LOCKED): two replicas never post the same one at once.
  boxpp::Outcome<std::vector<LedgerPostingData>> pendingLedgerPostings(std::uint32_t limit) noexcept;

  std::optional<boxpp::Failure>
  markLedgerPosting(const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept;

  /// The ids of the pending postings of one payment transaction, oldest first (delivered right after
  /// the transaction that wrote them commits).
  boxpp::Outcome<std::vector<billing_api::OutboxRowId>> pendingLedgerPostingIds(const boxpp::Uuid& transactionUuid) noexcept;

  boxpp::Outcome<billing_api::OutboxRowId> addEvent(const NewEventOutboxData& event) noexcept;

  /// Up to `limit` pending events, oldest first, locked and skipped by every other worker.
  boxpp::Outcome<std::vector<EventOutboxData>> pendingEvents(std::uint32_t limit) noexcept;

  std::optional<boxpp::Failure>
  markEvent(const billing_api::OutboxRowId& id, billing_api::OutboxStatus status, const std::optional<std::string>& error) noexcept;

  // psp, hints_per_currency_per_psp, psp_per_country, psp_per_player and country_tax: the providers
  // and what they allow.

  boxpp::Outcome<std::optional<PspData>> psp(billing_api::PspId id) noexcept;

  /// Every provider, archived ones too.
  boxpp::Outcome<std::vector<PspData>> psps() noexcept;

  /// The provider's hints row for a player currency, std::nullopt when it has none.
  boxpp::Outcome<std::optional<PspHintsData>> hints(billing_api::PspId id, billing_api::Currency currency) noexcept;

  /// Every hints row of a provider (its player currencies).
  boxpp::Outcome<std::vector<PspHintsData>> hintsOf(billing_api::PspId id) noexcept;

  /// The cashier's rows for a player (today's GET /public/psps query): active, not archived
  /// providers with a live row for the player's traffic country, and either no live per-player rows or
  /// one for this player; one hints row each (several per provider when it has several currencies).
  boxpp::Outcome<std::vector<PspHintsData>> visibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept;

  /// The provider's withholding taxes for a country (country_tax joined with the provider's currency and
  /// its per-country row, as today's PspMysqlImpl).
  boxpp::Outcome<std::vector<CountryTaxData>> countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) noexcept;

  /// Adds a provider and its one hints row (in its own currency, as today).
  std::optional<boxpp::Failure> addPsp(const PspCreate& psp) noexcept;

  /// Changes a provider in place and its hints row in its currency. TODO(billing): today this archives
  /// the row and inserts a new id (bug B12); here the row is updated.
  std::optional<boxpp::Failure> updatePsp(const PspUpdate& update) noexcept;

  // player_payment_method and kyc_aml_card: what players paid with, and the cards and IBANs KYC verified.

  boxpp::Outcome<std::optional<PlayerPaymentMethodData>> paymentMethod(const billing_api::PlayerPaymentMethodId& id) noexcept;

  /// A player's methods, oldest first.
  boxpp::Outcome<std::vector<PlayerPaymentMethodData>> paymentMethods(const billing_api::PlayerId& player) noexcept;

  /// Today's savePaymentMethod: the method with this player, provider and account if there is one, else
  /// a new one. TODO(billing): today it swallows every error and returns nothing (PPM:171-204); here an
  /// error is the caller's to answer.
  boxpp::Outcome<PlayerPaymentMethodData> savePaymentMethod(const NewPlayerPaymentMethodData& method) noexcept;

  /// Internal's variant: keyed on the method's data instead of its account (IntPp:265-296).
  boxpp::Outcome<PlayerPaymentMethodData> savePaymentMethodByData(const NewPlayerPaymentMethodData& method) noexcept;

  /// The player's verified cards and IBANs (kyc_aml_card, live rows), oldest first. TODO(billing): today's
  /// queries don't filter archived or rejected verifications either; kept.
  boxpp::Outcome<std::vector<KycCardData>> kycCards(const billing_api::PlayerId& player) noexcept;

  /// Records a verification (Payplace links an approved deposit's card or IBAN to KYC).
  std::optional<boxpp::Failure> saveKycCard(const KycCardData& card) noexcept;

private:
  // Only BillingStorage borrows a connection and makes a BillingTx of it.
  friend class BillingStorage;

  // On the borrowed connection of `sql` (BillingStorage begins, commits and rolls back the transaction).
  explicit BillingTx(boxpp::SqlTransaction& sql) noexcept;

  /// Raw SQL with no result (an advisory lock).
  std::optional<boxpp::Failure> execute(const std::string& sql) noexcept;

  boxpp::SqlTransaction& sql_;
  sqlpp::postgresql::connection& connection_;
};

} // namespace billing
