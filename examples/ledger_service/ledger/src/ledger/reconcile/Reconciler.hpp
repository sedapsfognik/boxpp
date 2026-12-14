#pragma once

// Asynchronous, incremental invariant checks (proposal §8). Runs as a scheduled job; results go
// to metrics and alerts. Per account it continues from the last verified checkpoint. The options
// and the report are the protocol's models (ReconcileOptions, ReconcileReport, Violation).

#include "AccountData.hpp"
#include "MoneyConfig.hpp"
#include "ReconcileOptions.hpp"
#include "ReconcileReport.hpp"
#include "ledger/core/BalanceLink.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/engine/StorageReader.hpp"
#include "ledger/reconcile/Reconciliation.hpp"

#include <map>
#include <optional>
#include <string>

namespace ledger
{

class Reconciler
{
public:
  Reconciler(const Catalog& catalog, StorageReader& storage) noexcept;
  ReconcileReport run(const Reconciliation& reconciliation) noexcept;
  ReconcileReport run(const ReconcileOptions& options) noexcept;
  ReconcileReport run() noexcept; // defaultReconcileOptions()

private:
  // The checks of a run, in order. Each adds its findings to `report` and returns why the run
  // stopped (a storage failure, with where it happened), or nullopt. The first that stops ends the run.
  std::optional<std::string> runChecks(const Reconciliation& reconciliation, ReconcileReport::Fields& report) noexcept;

  // Every account, `batch` at a time; `moneyConfigs` gets each account's money config, for the
  // journal entries' checks.
  std::optional<std::string>
  checkAccounts(const Reconciliation& reconciliation, ReconcileReport::Fields& report, std::map<AccountId, MoneyConfig>& moneyConfigs) noexcept;
  // One account: I2 (balance = chain), I3 (seq contiguous), I4 (no forbidden negative), I10 (shape,
  // owner), closed accounts hold 0 (I7, generic form); a clean account's checkpoint moves on.
  std::optional<std::string> checkAccount(const Reconciliation& reconciliation, const AccountData& account, ReconcileReport::Fields& report) noexcept;
  // Every journal entry after the run's start, `batch` at a time (checkJournalEntry).
  std::optional<std::string>
  checkJournalEntries(const Reconciliation& reconciliation, const std::map<AccountId, MoneyConfig>& moneyConfigs, ReconcileReport::Fields& report) noexcept;
  // I9: the global Σ of balances is 0 per money config.
  std::optional<std::string> checkBalanceSums(ReconcileReport::Fields& report) noexcept;
  // I11: the catalog's balance link holds per money config (e.g. rake points issued == house_rake x 10^6).
  std::optional<std::string> checkBalanceLink(const BalanceLink& link, ReconcileReport::Fields& report) noexcept;

  const Catalog& catalog_;
  StorageReader& storage_;
};

} // namespace ledger
