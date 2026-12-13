#pragma once

// What several casino templates share (private to the module): a round's key and links, a bonus's
// wallet and its state. The templates themselves are in ledger/templates/casino.h, one file each here.

#include "CasinoRound.hpp"
#include "CasinoWallet.hpp"
#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "generated/cpp/types/RefId.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"

#include <optional>
#include <string>
#include <vector>

#include <initializer_list>

namespace ledger::templates::casino
{

using R          = Result<JournalEntrySpec>;
using BonusState = ledger_api::CasinoBonusState;
using ledger_api::RefId;

// A round's callback (CasinoBetPlaced, CasinoWinPaid, CasinoRolledBack: a CasinoRound) is keyed by
// the callback id and linked to the round, the callback and the bonus that owns the round, if any.
Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept;
std::vector<JournalEntryLink> roundLinks(const CasinoRound& round) noexcept;

// A bonus's wallet: its player, the money config of its money (every Funds passed with it must be in
// it) and the bonus.
CasinoWallet walletOf(const PlayerId& playerId, const MoneyConfig& moneyConfig, const RefId& bonusId) noexcept;

// The wallet's accounts, then `more`.
std::vector<Account> walletReads(const CasinoWallet& wallet, std::initializer_list<Account> more = {}) noexcept;

// Whether `funds`, if any, are in the bonus's money config; the words when they aren't.
bool inMoneyConfig(const MoneyConfig& moneyConfig, const std::optional<Funds>& funds) noexcept;
std::string notInBonusMoneyConfig() noexcept;

// The bonus's state on the locked balances: Active while bonus_live holds 1; after it settled,
// Completed if its allowance is still open, Cancelled if not.
BonusState stateOf(const BalanceView& v, const CasinoWallet& wallet) noexcept;

} // namespace ledger::templates::casino
