#pragma once

#include "generated/cpp/clients/LedgerServiceAdminAtLeastOnce.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/requests/PspCreate.hpp"
#include "generated/cpp/models/requests/PspUpdate.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/NewPaymentTransactionData.hpp"
#include "generated/cpp/models/storage/NewPlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/FiscalReceiptId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/RmqAtLeastOnce.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/types/Uuid.hpp>
#include <sqlpp11/postgresql/connection.h>

namespace boxpp
{
class RmqClient;
} // namespace boxpp

namespace billing_api
{
class LedgerServiceAdminClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing
{

/// One PostgreSQL connection of the `billing` database, borrowed for one unit of work: inside a
/// transaction when BillingStorage::write() runs it, on its own when read() does. Its members are
/// every query billing makes (BillingStorage's reads run them too): the locks, the appends, the
/// at-least-once calls and the reads that must see the transaction. Each takes and returns generated models
/// (`…Data`, the requests), strong types and enums; no row, SQL or sqlpp11 type leaves it, and nothing
/// throws: sqlpp11 is caught inside (boxpp::SqlTransaction's run() and guarded()), its failure a boxpp::StorageError.
class BillingTx
{
public:
  // payment_transaction: the payments' history. A deposit or a withdrawal is a uuid with append-only
  // rows; its status is the latest row's type (today's `transaction`, payments only).

  /// Appends a status row and returns it as stored (its id and time).
  boxpp::StorageResult<PaymentTransactionData> appendRow(const NewPaymentTransactionData& row) noexcept;

  /// The uuid's latest row, std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getLatestRow(const boxpp::Uuid& uuid) noexcept;

  /// The same, with every row of the uuid locked until the transaction ends (SELECT … FOR UPDATE), so
  /// two webhooks or a webhook and a manager can't both act on the same status: whoever comes second
  /// sees the first one's row. TODO(billing): today's code reads without a lock (bug B9); this is the
  /// one behaviour change of the storage, and it only serialises what was a race.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getLatestRowLocked(const boxpp::Uuid& uuid) noexcept;

  /// The latest row carrying the provider's own id (any provider), unlocked: how a webhook that names only
  /// the provider's id finds its payment (P2Pay's searchRequestId). Lock the payment after with
  /// getLatestRowLocked.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getLatestRowByPspTxId(const billing_api::PspTxId& getPspTxId) noexcept;

  /// Every row of the uuid, oldest first.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> getHistory(const boxpp::Uuid& uuid) noexcept;

  /// One row by its id.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getRowById(const billing_api::PaymentTransactionRowId& id) noexcept;

  /// The uuid's first row of `type` (the original request), std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getFirstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

  /// The uuid's latest row of `type`.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> getLatestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) noexcept;

  /// Every row of a player with one of `types`, created at or after `since` (all when empty), newest first.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> getPlayerRows(const billing_api::PlayerId& player,
                                                                          const std::vector<billing_api::TransactionType>& types,
                                                                          std::optional<std::chrono::system_clock::time_point> since) noexcept;

  /// Every player row (all their payments), oldest first: reports group them by uuid.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> getAllPlayerRows(const billing_api::PlayerId& player) noexcept;

  /// Names a payment's fiscal receipt on every row of its uuid; how many rows it set.
  boxpp::StorageResult<std::uint64_t> setReceipt(const boxpp::Uuid& uuid, const billing_api::FiscalReceiptId& receipt) noexcept;

  /// The latest rows, one per uuid, of every payment whose latest row has one of `types` (the pending
  /// deposits of the global limits, the withdrawals waiting for approval).
  boxpp::StorageResult<std::vector<PaymentTransactionData>> getLatestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) noexcept;

  /// Serialises the deposit requests of one player until the transaction ends, so two of them can't both
  /// pass the global limits (today: SELECT player … FOR UPDATE, DA:51-59). TODO(billing): billing has no
  /// player row; a transaction-scoped advisory lock on the player stands for it.
  boxpp::StorageResult<void> lockPlayerDeposits(const billing_api::PlayerId& player) noexcept;

  // boxpp_outbox: what billing owes the ledger and RabbitMQ, written in the same transaction as the status
  // row that causes it and delivered by boxpp after the commit, again until done (docs/proposals/OUTBOX.md).

  /// The ledger's admin server at least once, in `payment`'s order: each call is written in this
  /// transaction (billing/ledger/LedgerRequests).
  billing_api::LedgerServiceAdminAtLeastOnce getLedgerAtLeastOnce(const boxpp::Uuid& payment) noexcept;

  /// RabbitMQ `events` at least once: billing's events (logic/events), written in this transaction.
  boxpp::RmqAtLeastOnce getEventsAtLeastOnce() noexcept;

  // psp, hints_per_currency_per_psp, psp_per_country, psp_per_player and country_tax: the providers
  // and what they allow.

  boxpp::StorageResult<std::optional<PspData>> getPsp(billing_api::PspId id) noexcept;

  /// Every provider, archived ones too.
  boxpp::StorageResult<std::vector<PspData>> getPsps() noexcept;

  /// The provider's hints row for a player currency, std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PspHintsData>> getHints(billing_api::PspId id, billing_api::Currency currency) noexcept;

  /// Every hints row of a provider (its player currencies).
  boxpp::StorageResult<std::vector<PspHintsData>> getHintsOf(billing_api::PspId id) noexcept;

  /// The cashier's rows for a player (today's GET /public/psps query): active, not archived
  /// providers with a live row for the player's traffic country, and either no live per-player rows or
  /// one for this player; one hints row each (several per provider when it has several currencies).
  boxpp::StorageResult<std::vector<PspHintsData>> getVisibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) noexcept;

  /// The provider's withholding taxes for a country (country_tax joined with the provider's currency and
  /// its per-country row, as today's PspMysqlImpl).
  boxpp::StorageResult<std::vector<CountryTaxData>> getCountryTaxes(billing_api::PspId id, const billing_api::CountryId& country) noexcept;

  /// Adds a provider and its one hints row (in its own currency, as today).
  boxpp::StorageResult<void> addPsp(const PspCreate& psp) noexcept;

  /// Changes a provider in place and its hints row in its currency. TODO(billing): today this archives
  /// the row and inserts a new id (bug B12); here the row is updated.
  boxpp::StorageResult<void> updatePsp(const PspUpdate& update) noexcept;

  // player_payment_method and kyc_aml_card: what players paid with, and the cards and IBANs KYC verified.

  boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> getPaymentMethod(const billing_api::PlayerPaymentMethodId& id) noexcept;

  /// A player's methods, oldest first.
  boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> getPaymentMethods(const billing_api::PlayerId& player) noexcept;

  /// Today's savePaymentMethod: the method with this player, provider and account if there is one, else
  /// a new one. TODO(billing): today it swallows every error and returns nothing (PPM:171-204); here an
  /// error is the caller's to answer.
  boxpp::StorageResult<PlayerPaymentMethodData> savePaymentMethod(const NewPlayerPaymentMethodData& method) noexcept;

  /// Internal's variant: keyed on the method's data instead of its account (IntPp:265-296).
  boxpp::StorageResult<PlayerPaymentMethodData> savePaymentMethodByData(const NewPlayerPaymentMethodData& method) noexcept;

  /// The player's verified cards and IBANs (kyc_aml_card, live rows), oldest first. TODO(billing): today's
  /// queries don't filter archived or rejected verifications either; kept.
  boxpp::StorageResult<std::vector<KycCardData>> getKycCards(const billing_api::PlayerId& player) noexcept;

  /// Records a verification (Payplace links an approved deposit's card or IBAN to KYC).
  boxpp::StorageResult<void> saveKycCard(const KycCardData& card) noexcept;

private:
  // Only BillingStorage borrows a connection and makes a BillingTx of it.
  friend class BillingStorage;

  // On the borrowed connection of `sql` (BillingStorage begins, commits and rolls back the transaction);
  // the at-least-once calls go to `ledgerAdmin` and to `events` (both the service's, which outlive it).
  BillingTx(boxpp::SqlTransaction& sql, const billing_api::LedgerServiceAdminClient& ledgerAdmin, const std::function<boxpp::RmqClient&()>& events) noexcept;

  /// Raw SQL with no result (an advisory lock).
  boxpp::StorageResult<void> execute(const std::string& sql) noexcept;

  boxpp::SqlTransaction& sql_;
  sqlpp::postgresql::connection& connection_;
  const billing_api::LedgerServiceAdminClient& ledgerAdmin_;
  const std::function<boxpp::RmqClient&()>& events_;
};

} // namespace billing
