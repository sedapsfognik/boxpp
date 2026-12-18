#pragma once

#include "Account.hpp"
#include "CasinoWallet.hpp"
#include "MoneyConfig.hpp"
#include "logic/core/BalanceView.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <vector>

#include <initializer_list>

namespace ledger::operations::casino
{

// A bonus's wallet: its player, the money config of its money (every Funds passed with it must be in
// it) and the bonus.
CasinoWallet getWallet(const PlayerId& playerId, const MoneyConfig& moneyConfig, const ExternalRefId& bonusId) noexcept;

// The wallet's accounts, then `more`.
std::vector<Account> getWalletReads(const CasinoWallet& wallet, std::initializer_list<Account> more = {}) noexcept;

// The bonus's state on the locked balances: Active while bonus_live holds 1; after it settled,
// Completed if its allowance is still open, Cancelled if not.
CasinoBonusState getBonusState(const BalanceView& balances, const CasinoWallet& wallet) noexcept;

} // namespace ledger::operations::casino
