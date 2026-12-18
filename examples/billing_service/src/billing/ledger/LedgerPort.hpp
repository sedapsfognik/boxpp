#pragma once

#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/ServiceResult.hpp>

namespace billing_api
{
class LedgerServicePublicClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::ledger
{

/// The ledger's balances, through its generated client: what billing reads of the money (docs/DESIGN.md
/// §2). What billing books is written as at-least-once calls to the ledger's admin server with the status
/// row that causes it (billing/ledger/LedgerRequests, docs/proposals/OUTBOX.md).
class LedgerPort
{
public:
  /// The service's client of the ledger's public server (BillingService's `ledger_public`), which outlives it.
  explicit LedgerPort(const billing_api::LedgerServicePublicClient& reads) noexcept;

  /// The player's available balance in a money config (0 when the player has no such account yet).
  boxpp::ServiceResult<billing_api::Cents> getAvailableBalance(const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) const noexcept;

private:
  const billing_api::LedgerServicePublicClient& reads_;
};

} // namespace billing::ledger
