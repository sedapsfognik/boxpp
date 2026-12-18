#pragma once

#include "generated/cpp/boxpp/Delivery.hpp"
#include "generated/cpp/clients/LedgerServiceAdminVerdicts.hpp"
#include "generated/cpp/models/Receipt.hpp"

#include <vector>

namespace billing::ledger
{

/// What billing makes of the ledger's 207, a Receipt per item, for its at-least-once postings (a batch of
/// one each, docs/proposals/OUTBOX.md): Posted, AlreadyPosted and NothingToPost are delivered (booked now
/// or before); Unavailable and RetryTransaction are retried; every other result is refused for good
/// (insufficient funds, invalid), and BillingService::onRefused runs.
class LedgerVerdicts final : public billing_api::LedgerServiceAdminVerdicts
{
public:
  boxpp::Delivery getVerdictOf(const std::vector<Receipt>& answer) const noexcept override;
};

} // namespace billing::ledger
