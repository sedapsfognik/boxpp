#pragma once

// What the handlers read from the ledger, as the API's models: the engine's reads return the stored
// `…Data` models, and an AccountBalance or an Account is the stored AccountData's ancestor.

#include "generated/cpp/models/JournalEntry.hpp"
#include "generated/cpp/models/PlayerBalances.hpp"
#include "generated/cpp/models/WithdrawalRevision.hpp"
#include "generated/cpp/types/ExternalRefId.hpp"
#include "generated/cpp/types/JournalEntryId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "src/glue/CasinoLegs.hpp"
#include "src/glue/ReadAnswer.hpp"

#include <vector>

namespace ledger_service
{

ReadAnswer<PlayerBalances> playerBalances(const ledger_api::PlayerId& player) noexcept;

ReadAnswer<WithdrawalRevision> withdrawalRevision(const ledger_api::PlayerId& player) noexcept;

ReadAnswer<JournalEntry> journalEntry(const ledger_api::JournalEntryId& id) noexcept;

// The legs a rollback of these casino callbacks turns back, read before the rollback is posted.
CasinoLegs casinoLegsOf(const std::vector<ledger_api::ExternalRefId>& callbackIds) noexcept;

} // namespace ledger_service
