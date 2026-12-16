#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/PspId.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/KycCardData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "generated/cpp/models/storage/PlayerPaymentMethodData.hpp"
#include "generated/cpp/models/storage/PspData.hpp"
#include "generated/cpp/models/storage/PspHintsData.hpp"
#include "generated/cpp/types/CountryId.hpp"
#include "generated/cpp/types/PaymentTransactionRowId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PlayerPaymentMethodId.hpp"
#include "generated/cpp/types/PspTxId.hpp"

#include <chrono>
#include <functional>
#include <optional>
#include <vector>

#include <boxpp/service/Outcome.hpp>
#include <boxpp/service/databases/PostgresConnectionGuard.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/types/Uuid.hpp>

namespace boxpp
{
class Outbox;
class RmqClient;
} // namespace boxpp

namespace billing
{

/// The `billing` database: the only door to billing's data. Every unit of work borrows one pooled
/// connection (billing's `billingPostgres()`), runs on it and gives it back. Its reads each run one
/// query on a connection of their own; write() runs work in one transaction (BillingTx), committed only
/// when it succeeds, and read() runs several reads on one connection. Everything that goes in or comes
/// out is a generated model of the spec (`…Data`, the requests), a strong type or an enum: no SQL, row
/// or sqlpp11 type leaves the storage (storage/BillingTx.cpp holds every query). The storage is written
/// by AI and performance-tested (boxpp's rule: no storage spec or generator), so it grows as the data
/// needs.
class BillingStorage
{
public:
  /// Lends a connection from the pool: empty when the pool isn't connected.
  using Lender = std::function<std::optional<boxpp::PostgresConnectionGuard>()>;
  /// The `events` RabbitMQ connection, which exists once the service started.
  using EventsConnection = std::function<boxpp::RmqClient&()>;

  /// Its transactions begin with the service's `outbox`, so a commit delivers the at-least-once calls they
  /// wrote (docs/proposals/OUTBOX.md): to `ledgerAdmin` and on `events`. `outbox` and `ledgerAdmin` are the
  /// service's and outlive the storage.
  BillingStorage(Lender lender, const boxpp::Outbox& outbox, const billing_api::LedgerServiceAdminClient& ledgerAdmin, EventsConnection events) noexcept;

  /// `work` in one transaction: committed when it returns a value, rolled back when it fails. Every
  /// statement waits at most 2 s for a lock (today's code waits forever; a request that can't get its
  /// row answers Unavailable instead).
  template<class T>
  boxpp::Outcome<T> write(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept;

  /// `work` on a connection, outside a transaction: several reads on one connection.
  template<class T>
  boxpp::Outcome<T> read(const std::function<boxpp::Outcome<T>(BillingTx&)>& work) const noexcept;

  /// The same as write(), for work with no value.
  std::optional<boxpp::Failure> writeStatus(const std::function<std::optional<boxpp::Failure>(BillingTx&)>& work) const noexcept;

  /// The storage's members on a transaction boxpp began: the one that records a refused at-least-once call
  /// (BillingService::onRefused), which commits or rolls back with what is done in it.
  BillingTx inside(boxpp::SqlTransaction& sql) const noexcept;

  // Reads of committed data, one query each on a borrowed connection (BillingTx's of the same name
  // says what each returns).

  /// The uuid's latest row, std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRow(const boxpp::Uuid& uuid) const noexcept;

  /// The latest row carrying the provider's own id (any provider): how a webhook that names only the
  /// provider's id finds its payment.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowByPspTxId(const billing_api::PspTxId& pspTxId) const noexcept;

  /// Every row of the uuid, oldest first.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> history(const boxpp::Uuid& uuid) const noexcept;

  /// One row by its id.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> rowById(const billing_api::PaymentTransactionRowId& id) const noexcept;

  /// The uuid's first row of `type` (the original request), std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> firstRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept;

  /// The uuid's latest row of `type`.
  boxpp::StorageResult<std::optional<PaymentTransactionData>> latestRowOfType(const boxpp::Uuid& uuid, billing_api::TransactionType type) const noexcept;

  /// Every row of a player with one of `types`, created at or after `since` (all when empty), newest first.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> playerRows(const billing_api::PlayerId& player,
                                                                       const std::vector<billing_api::TransactionType>& types,
                                                                       std::optional<std::chrono::system_clock::time_point> since) const noexcept;

  /// Every player row (all their payments), oldest first.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> allPlayerRows(const billing_api::PlayerId& player) const noexcept;

  /// The latest rows, one per uuid, of every payment whose latest row has one of `types`.
  boxpp::StorageResult<std::vector<PaymentTransactionData>> latestRowsWithTypes(const std::vector<billing_api::TransactionType>& types) const noexcept;

  /// One provider, std::nullopt when it has no row.
  boxpp::StorageResult<std::optional<PspData>> psp(billing_api::PspId id) const noexcept;

  /// Every provider, archived ones too.
  boxpp::StorageResult<std::vector<PspData>> psps() const noexcept;

  /// The provider's hints row for a player currency, std::nullopt when it has none.
  boxpp::StorageResult<std::optional<PspHintsData>> hints(billing_api::PspId id, billing_api::Currency currency) const noexcept;

  /// Every hints row of a provider (its player currencies).
  boxpp::StorageResult<std::vector<PspHintsData>> hintsOf(billing_api::PspId id) const noexcept;

  /// The cashier's hints rows for a player (BillingTx::visibleHints).
  boxpp::StorageResult<std::vector<PspHintsData>> visibleHints(const billing_api::CountryId& country, const billing_api::PlayerId& player) const noexcept;

  /// The provider's withholding taxes for a country.
  boxpp::StorageResult<std::vector<CountryTaxData>> countryTaxes(billing_api::PspId id, const billing_api::CountryId& country) const noexcept;

  /// One payment method, std::nullopt when there is none.
  boxpp::StorageResult<std::optional<PlayerPaymentMethodData>> paymentMethod(const billing_api::PlayerPaymentMethodId& id) const noexcept;

  /// A player's methods, oldest first.
  boxpp::StorageResult<std::vector<PlayerPaymentMethodData>> paymentMethods(const billing_api::PlayerId& player) const noexcept;

  /// The player's verified cards and IBANs, oldest first.
  boxpp::StorageResult<std::vector<KycCardData>> kycCards(const billing_api::PlayerId& player) const noexcept;

private:
  std::optional<boxpp::PostgresConnectionGuard> lend() const noexcept;

  /// `work` on a connection of its own, outside a transaction: the reads above.
  template<class T>
  boxpp::StorageResult<T> readStored(const std::function<boxpp::StorageResult<T>(BillingTx&)>& work) const noexcept;

  Lender lender_;
  const boxpp::Outbox& outbox_;
  const billing_api::LedgerServiceAdminClient& ledgerAdmin_;
  EventsConnection events_;
};

} // namespace billing

#include "billing/storage/BillingStorage.tpp"
