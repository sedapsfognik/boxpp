#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/core/PostingAnswer.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/LedgerPostingData.hpp"

#include <optional>

#include <boxpp/service/Outcome.hpp>

namespace billing::withdrawals
{

/// A withdrawal hold the ledger refused when chron/ledger_outbox delivered it late (the request answered
/// while the ledger was down): the withdrawal is closed with WithdrawalRequestedByPlayerFailed, the
/// ledger's reason as its response, so it doesn't wait for approval with nothing held. Any other refused
/// posting is left as it is (logged by the outbox: a bug or a race to look at). Runs in the outbox's
/// transaction (ledger::deliverPending's RefusalHandler).
std::optional<boxpp::Failure>
closeRefusedHold(BillingTx& tx, const BillingSettings& settings, const LedgerPostingData& posting, const PostingAnswer& answer) noexcept;

} // namespace billing::withdrawals
