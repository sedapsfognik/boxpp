#include "support/LoadRequests.hpp"

#include "generated/cpp/enums/UpdateBalanceReasonConversions.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "support/RequestJson.hpp"
#include "support/TestMoney.hpp"

namespace ledger::test
{

namespace
{

std::string quoted(const std::string& text) noexcept
{
  return "\"" + text + "\"";
}

std::string reasonNumber(const UpdateBalanceReason reason) noexcept
{
  return std::to_string(ledger_api::toInt(reason));
}

std::string tableId(const std::uint32_t table) noexcept
{
  return "load-t" + std::to_string(table);
}

} // namespace

std::string fundJson(const std::uint64_t player) noexcept
{
  return R"({"player_id":)" + std::to_string(player) + R"(,"idempotency_key":)" + quoted("load-fund:" + std::to_string(player)) + R"(,"reason_id":)" +
         reasonNumber(UpdateBalanceReason::Initial) + R"(,"funds":)" + fundsJson(kEur, kLoadFunding) + "}";
}

std::string casinoBetJson(const std::uint64_t player, const std::string& aggregator, const std::string& id) noexcept
{
  return R"({"player_id":)" + std::to_string(player) + R"(,"aggregator_id":)" + quoted(aggregator) + R"(,"round_id":)" + quoted("r" + id) +
         R"(,"aggregator_tx_id":)" + quoted("b" + id) + R"(,"reason_id":)" + reasonNumber(UpdateBalanceReason::CasinoBet) + R"(,"stake":)" +
         fundsJson(kEur, 1) + "}";
}

std::string buyInJson(const std::uint32_t table, const std::uint64_t seat) noexcept
{
  const std::uint64_t player = seatedPlayer(table, seat);
  return R"({"player_id":)" + std::to_string(player) + R"(,"idempotency_key":)" + quoted("buyin:" + tableId(table) + ":" + std::to_string(player)) +
         R"(,"reason_id":)" + reasonNumber(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + quoted(tableId(table)) + R"(,"funds":)" +
         fundsJson(kEur, kLoadChips) + "}";
}

std::string handJson(const std::uint32_t table, const std::string& handId, const std::uint64_t winner) noexcept
{
  std::string players;
  for (std::uint64_t seat = 0; seat < kLoadSeats; ++seat)
  {
    const bool won = seat == winner;
    players += (players.empty() ? "" : ",") + std::string(R"({"player_id":)") + std::to_string(seatedPlayer(table, seat)) + R"(,"net":)" +
               fundsJson(kEur, won ? 4 : -1) + R"(,"participation":)" + (won ? "0" : "200000") + R"(,"left_table":false})";
  }

  return R"({"idempotency_key":)" + quoted("hand:" + tableId(table) + ":" + handId) + R"(,"table_id":)" + quoted(tableId(table)) + R"(,"hand_id":)" +
         quoted(handId) + R"(,"rake":)" + fundsJson(kEur, 1) + R"(,"players":[)" + players + R"(],"reason_id":)" + reasonNumber(UpdateBalanceReason::WinLoss) +
         "}";
}

std::uint64_t seatedPlayer(const std::uint32_t table, const std::uint64_t seat) noexcept
{
  return kLoadPokerPlayersFrom + table * kLoadSeats + seat;
}

} // namespace ledger::test
