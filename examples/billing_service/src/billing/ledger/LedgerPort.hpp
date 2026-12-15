#pragma once

#include "generated/cpp/models/MoneyConfig.hpp"
#include "generated/cpp/models/core/PostingAnswer.hpp"
#include "generated/cpp/models/storage/LedgerPostingData.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/PlayerId.hpp"

#include <boxpp/service/Outcome.hpp>

namespace billing_api
{
class LedgerServiceAdminClient;  // NOLINT(readability-identifier-naming): generated client
class LedgerServicePublicClient; // NOLINT(readability-identifier-naming): generated client
} // namespace billing_api

namespace billing::ledger
{

/// The ledger, through its generated clients: billing's one way to move or read money
/// (docs/DESIGN.md §2). Postings come from the outbox (LedgerOutbox): post() sends one, as the JSON
/// the outbox row keeps, to the endpoint its call names, and says what the ledger did.
class LedgerPort
{
public:
  /// The service's clients of the ledger's admin (postings) and public (balances) servers
  /// (BillingService's `ledger_admin` and `ledger_public` clients), which outlive it.
  LedgerPort(const billing_api::LedgerServiceAdminClient& admin, const billing_api::LedgerServicePublicClient& reads) noexcept;

  PostingAnswer post(const LedgerPostingData& posting) const noexcept;

  /// The player's available balance in a money config (0 when the player has no such account yet).
  boxpp::Outcome<billing_api::Cents> availableBalance(const billing_api::PlayerId& player, const MoneyConfig& moneyConfig) const noexcept;

private:
  const billing_api::LedgerServiceAdminClient& admin_;
  const billing_api::LedgerServicePublicClient& reads_;
};

} // namespace billing::ledger
