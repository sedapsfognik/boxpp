#pragma once

// The requests the load tests post, as a client sends them (JSON), so the engine tests and the HTTP
// tests post the same operations. Casino players are 1..kLoadCasinoPlayers; poker players start at
// kLoadPokerPlayersFrom, kLoadSeats to a table, table t seating the next kLoadSeats.

#include <cstdint>
#include <string>

namespace ledger::test
{

inline constexpr std::uint64_t kLoadCasinoPlayers    = 8192;
inline constexpr std::uint64_t kLoadPokerPlayersFrom = 1'000'000;
inline constexpr std::uint64_t kLoadSeats            = 6;
inline constexpr std::int64_t kLoadFunding           = 1'000'000'000;
inline constexpr std::int64_t kLoadChips             = 100'000'000;

// BalanceOpened: kLoadFunding EUR for `player`, once (its key is the player's).
std::string fundJson(std::uint64_t player) noexcept;
// CasinoBetPlaced: a one-cent EUR bet by `player` at `aggregator`, round and callback named by `id`.
std::string casinoBetJson(std::uint64_t player, const std::string& aggregator, const std::string& id) noexcept;
// PokerBoughtIn: kLoadChips EUR onto table `table` for its `seat`, once.
std::string buyInJson(std::uint32_t table, std::uint64_t seat) noexcept;
// PokerHandNetsSettled: hand `handId` at table `table`, six players, seat `winner` wins 4 and the
// other five lose 1, the rake is 1 cent and the five losers paid it.
std::string handJson(std::uint32_t table, const std::string& handId, std::uint64_t winner) noexcept;
// The id of `table`'s seat `seat`.
std::uint64_t seatedPlayer(std::uint32_t table, std::uint64_t seat) noexcept;

} // namespace ledger::test
