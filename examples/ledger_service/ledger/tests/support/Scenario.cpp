#include "support/Scenario.hpp"

#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "DepositApprovedValidator.hpp"
#include "DepositChargedBackValidator.hpp"
#include "DepositExtrasValidator.hpp"
#include "HandSettlementValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PotContributionValidator.hpp"
#include "PotValidator.hpp"
#include "PotWinnerValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "WithdrawalReturnedValidator.hpp"
#include "WithdrawalWithheldValidator.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/poker/AllocateHand.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"
#include "support/RequestJson.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <iterator>
#include <map>

#include <boxpp/CheckedAccess.hpp>
#include <gtest/gtest.h>

namespace ledger::test
{

Scenario::Scenario(Ledger& ledger, const std::uint32_t seed, const std::uint32_t players) noexcept
  : ledger_(ledger)
  , rng_(seed)
  , players_(players == 0 ? 1 : players)
{
}

ScenarioStats Scenario::run(const std::uint64_t steps) noexcept
{
  ScenarioStats stats;
  for (std::uint64_t stepNumber = 0; stepNumber < steps; ++stepNumber)
  {
    const PostingResult result = step(stepNumber);
    stats.results.try_emplace(result, 0).first->second++;
    stats.steps++;
  }
  return stats;
}

template<class Container>
const typename Container::value_type* Scenario::pick(const Container& container) noexcept
{
  return container.empty() ? nullptr : boxpp::elementAt(container, rng_() % container.size());
}

std::uint64_t Scenario::player() noexcept
{
  return rng_() % players_ + 1;
}

Amount Scenario::amount(const std::uint64_t max) noexcept
{
  return static_cast<Amount>(rng_() % max) + 1;
}

MoneyConfig Scenario::randomMoneyConfig() noexcept
{
  return rng_() % 4 == 0 ? kUsd : kEur;
}

std::string Scenario::id(const char* prefix, const std::uint64_t counter) noexcept
{
  return std::string(prefix) + std::to_string(counter);
}

PostingResult Scenario::post(const Result<JournalEntrySpec>& spec) noexcept
{
  if (!spec.value)
  {
    return PostingResult::Invalid;
  }
  const auto out = ledger_.post(*spec.value);
  if (out.result() == PostingResult::Posted && out.journal_entry_id())
  {
    posted_.push_back(*out.journal_entry_id());
    if (rng_() % 8 == 0)
    {
      replay_.push_back(*spec.value);
    }
  }
  return out.result();
}

std::string Scenario::object(const std::string& fields) noexcept
{
  return "{" + fields + "}";
}

std::string Scenario::text(const char* name, const std::string& value) noexcept
{
  return std::string("\"") + name + "\":\"" + value + "\"";
}

std::string Scenario::number(const char* name, const std::uint64_t value) noexcept
{
  return std::string("\"") + name + "\":" + std::to_string(value);
}

std::string Scenario::fundsField(const char* name, const MoneyConfig& moneyConfig, const Amount amount) noexcept
{
  return std::string("\"") + name + "\":" + fundsJson(moneyConfig, amount);
}

std::string Scenario::payment(const std::uint64_t player,
                              const MoneyConfig& moneyConfig,
                              const Amount amount,
                              const ledger_api::PaymentProvider provider,
                              const std::string& transactionId) noexcept
{
  return number("player_id", player) + "," + fundsField("funds", moneyConfig, amount) + "," + number("provider", ledger_api::toInt(provider)) + "," +
         text("transaction_id", transactionId);
}

std::string Scenario::operation(const std::uint64_t player, const std::string& key, const UpdateBalanceReason reason) noexcept
{
  return number("player_id", player) + "," + text("idempotency_key", key) + "," + number("reason_id", ledger_api::toInt(reason));
}

std::string
Scenario::casinoRound(const std::uint64_t player, const std::string& roundId, const std::string& txId, const UpdateBalanceReason reason) const noexcept
{
  const auto bonus = bonusOf(player);
  return number("player_id", player) + "," + text("aggregator_id", "slotegrator") + "," + text("round_id", roundId) + "," + text("aggregator_tx_id", txId) +
         (bonus ? "," + text("bonus_id", *bonus) : std::string()) + "," + number("reason_id", ledger_api::toInt(reason));
}

PostingResult Scenario::hand(const std::string& table, const std::string& handId, const std::uint64_t playerA, const std::uint64_t playerB) noexcept
{
  const Amount stakeA = amount(30);
  const Amount stakeB = amount(30);
  const Amount rake   = (stakeA + stakeB) / 20;
  // The hand with the per-player results the game server reports.
  const auto settlement = [&](const std::vector<PlayerNet>& reported) noexcept
  {
    return make<HandSettlementValidator>({
      .table_id      = strong<ledger_api::RefId>(table),
      .hand_id       = strong<ledger_api::RefId>(handId),
      .money_config  = kEur,
      .pots          = {make<PotValidator>({
                 .rake          = strong<ledger_api::CentsOrZero>(rake),
                 .contributions = {make<PotContributionValidator>({
                                     .player_id = strong<PlayerId>(playerA),
                                     .amount    = strong<PositiveCents>(stakeA),
                          }),
                                   make<PotContributionValidator>({
                                     .player_id = strong<PlayerId>(playerB),
                                     .amount    = strong<PositiveCents>(stakeB),
                          })},
                 .winners       = {make<PotWinnerValidator>({
                         .player_id = strong<PlayerId>(playerB),
                         .share     = strong<ledger_api::PotShare>(1),
        })},
      })},
      .reported_nets = reported,
      .reported_rake = strong<ledger_api::CentsOrZero>(rake),
      .rake_shards   = 16,
      .reason_id     = UpdateBalanceReason::WinLoss,
    });
  };
  const auto allocation = templates::poker::allocateHand(settlement({}));
  if (!allocation.value)
  {
    return PostingResult::Invalid;
  }
  return post(templates::poker::handSettled(settlement(allocation.value->nets())));
}

PostingResult Scenario::step(const std::uint64_t stepNumber) noexcept
{
  using namespace templates;
  // Every draw is its own statement, in the order the old argument structs drew them: the order of
  // a `+` chain's operands is unspecified.
  switch (rng_() % 16)
  {
    case 0:
    case 1:
    {
      const MoneyConfig moneyConfig    = randomMoneyConfig();
      const std::uint64_t playerNumber = player();
      const Amount drawnAmount         = amount(500);
      const auto provider              = rng_() % 2 ? ledger_api::PaymentProvider::Skrill : ledger_api::PaymentProvider::MuchBetter;
      const std::optional<Amount> fee  = rng_() % 3 == 0 ? std::optional<Amount>(amount(5)) : std::nullopt;
      const auto extras = fee ? std::optional<DepositExtras>(make<DepositExtrasValidator>({.house_absorbed_fee = funds(moneyConfig, *fee)})) : std::nullopt;
      return post(deposit::approved(
        request<DepositApprovedValidator>(object(payment(playerNumber, moneyConfig, drawnAmount, provider, uuid(1000000 + stepNumber)))), extras));
    }
    case 2:
    {
      const std::uint64_t playerNumber = player();
      const MoneyConfig moneyConfig    = randomMoneyConfig();
      const Amount drawnAmount         = amount(200);
      const std::string withdrawal{payment(playerNumber, moneyConfig, drawnAmount, ledger_api::PaymentProvider::Skrill, uuid(2000000 + stepNumber))};
      pendingWithdrawals_.push_back(withdrawal);
      return post(withdrawal::requested(request<WithdrawalRequestedValidator>(object(withdrawal))));
    }
    case 3:
    {
      const auto* const picked = pick(pendingWithdrawals_);
      if (!picked)
      {
        return PostingResult::Invalid;
      }
      const std::string withdrawal = *picked;
      switch (rng_() % 3)
      {
        case 0:
          return post(withdrawal::paid(request<WithdrawalPaidValidator>(object(withdrawal))));
        case 1:
          return post(withdrawal::returned(request<WithdrawalReturnedValidator>(
            object(withdrawal + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalCancelByPlayer))))));
        default:
          return post(withdrawal::withheld(request<WithdrawalWithheldValidator>(
            object(withdrawal + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalDeclineByPrm))))));
      }
    }
    case 4:
    {
      const std::uint64_t playerNumber = player();
      const MoneyConfig moneyConfig    = randomMoneyConfig();
      const Amount drawnAmount         = amount(100);
      return post(deposit::chargedBack(request<DepositChargedBackValidator>(
        object(payment(playerNumber, moneyConfig, drawnAmount, ledger_api::PaymentProvider::MuchBetter, uuid(3000000 + stepNumber)) + "," +
               text("provider_status", "cb")))));
    }
    case 5:
    {
      const std::uint64_t from      = player();
      const std::uint64_t to        = player();
      const MoneyConfig moneyConfig = randomMoneyConfig();
      const Amount drawnAmount      = amount(100);
      return post(p2p::transferred(
        request<P2pTransferredValidator>(object(number("from_player_id", from) + "," + number("to_player_id", to) + "," +
                                                fundsField("funds", moneyConfig, drawnAmount) + "," + text("idempotency_key", id("p2p", stepNumber))))));
    }
    case 6:
    {
      const std::uint64_t playerNumber = player();
      const MoneyConfig moneyConfig    = randomMoneyConfig();
      const Amount drawnAmount         = amount(50);
      return post(
        promo::credited(request<PromoCreditedValidator>(object(operation(playerNumber, id("promo", stepNumber), UpdateBalanceReason::ReferralBonus) + "," +
                                                               text("campaign_id", "camp") + "," + fundsField("funds", moneyConfig, drawnAmount)))));
    }
    case 7:
    {
      const std::uint64_t playerNumber = player();
      const std::string table          = "tbl" + std::to_string(rng_() % 3);
      const Amount chips               = amount(200);
      const auto result                = post(poker::boughtIn(request<PokerBoughtInValidator>(object(
        operation(playerNumber, id("bi", stepNumber), UpdateBalanceReason::Rebuy) + "," + text("table_id", table) + "," + fundsField("funds", kEur, chips)))));
      if (result == PostingResult::Posted)
      {
        tables_.insert({playerNumber, table});
      }
      return result;
    }
    case 8:
    {
      // A hand between two seated players at the same table.
      std::vector<std::uint64_t> seated;
      const std::string table = "tbl" + std::to_string(rng_() % 3);
      for (const auto& [playerNumber, seatedTable] : tables_)
      {
        if (seatedTable == table)
        {
          seated.push_back(playerNumber);
        }
      }
      if (seated.size() < 2)
      {
        return PostingResult::Invalid;
      }
      const auto* const pickedA = pick(seated);
      const auto* const pickedB = pick(seated);
      if (!pickedA || !pickedB || *pickedA == *pickedB)
      {
        return PostingResult::Invalid;
      }
      return hand(table, id("hand", stepNumber), *pickedA, *pickedB);
    }
    case 9:
    {
      if (tables_.empty())
      {
        return PostingResult::Invalid;
      }
      const auto it = std::next(tables_.begin(), static_cast<std::int64_t>(rng_() % tables_.size()));
      const auto result =
        post(poker::cashedOut(request<PokerCashedOutValidator>(object(operation(it->first, id("co", stepNumber), UpdateBalanceReason::Cashout) + "," +
                                                                      text("table_id", it->second) + ",\"money_config\":" + moneyJson(kEur)))));
      tables_.erase(it);
      return result;
    }
    case 10:
    {
      const std::uint64_t playerNumber = player();
      const std::string bonusId        = id("bonus", stepNumber);
      const std::string depositId      = uuid(4000000 + stepNumber);
      const Amount reserve             = amount(20);
      const auto reserved              = post(casino::depositReserved(request<CasinoDepositReservedValidator>(
        object(number("player_id", playerNumber) + "," + text("deposit_id", depositId) + "," + fundsField("funds", kEur, reserve)))));
      if (reserved != PostingResult::Posted)
      {
        return reserved;
      }
      const Amount cap     = amount(100);
      const auto activated = post(casino::bonusActivated(request<CasinoBonusActivatedValidator>(
        object(number("player_id", playerNumber) + "," + text("bonus_id", bonusId) + "," + text("deposit_id", depositId) +
               ",\"money_config\":" + moneyJson(kEur) + "," + fundsField("cashout_cap", kEur, cap)))));
      if (activated == PostingResult::Posted)
      {
        bonuses_.push_back({playerNumber, bonusId});
      }
      return activated;
    }
    case 11:
    case 12:
    {
      // Not replayed: a bet is posted straight, as the old stream did.
      const std::uint64_t playerNumber = player();
      const Amount drawnAmount         = amount(40);
      const auto out                   = ledger_.post(casino::betPlaced(
        request<CasinoBetPlacedValidator>(object(casinoRound(playerNumber, id("round", stepNumber), id("bet", stepNumber), UpdateBalanceReason::CasinoBet) +
                                                 "," + fundsField("stake", kEur, drawnAmount)))));
      if (out.result() == PostingResult::Posted && out.journal_entry_id())
      {
        posted_.push_back(*out.journal_entry_id());
      }
      return out.result();
    }
    case 13:
    {
      const std::uint64_t playerNumber = player();
      const Amount drawnAmount         = amount(30);
      return post(casino::winPaid(
        request<CasinoWinPaidValidator>(object(casinoRound(playerNumber, id("round", stepNumber), id("win", stepNumber), UpdateBalanceReason::CasinoWin) + "," +
                                               fundsField("funds", kEur, drawnAmount)))));
    }
    case 14:
    {
      const auto* const target = pick(posted_);
      if (!target)
      {
        return PostingResult::Invalid;
      }
      return ledger_.reverse(*target, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result();
    }
    default:
    {
      const auto* const replayed = pick(replay_);
      if (!replayed)
      {
        return PostingResult::Invalid;
      }
      const auto result = ledger_.post(*replayed).result();
      EXPECT_EQ(result, PostingResult::AlreadyPosted) << "replay was not idempotent";
      return result;
    }
  }
}

std::optional<std::string> Scenario::bonusOf(const std::uint64_t player) const noexcept
{
  for (const auto& [playerNumber, bonusId] : bonuses_)
  {
    if (playerNumber == player)
    {
      return bonusId;
    }
  }
  return std::nullopt;
}

// The containers the scenario draws from.
template const std::string* Scenario::pick(const std::vector<std::string>&) noexcept;
template const std::uint64_t* Scenario::pick(const std::vector<std::uint64_t>&) noexcept;
template const JournalEntryId* Scenario::pick(const std::vector<JournalEntryId>&) noexcept;
template const JournalEntrySpec* Scenario::pick(const std::vector<JournalEntrySpec>&) noexcept;

} // namespace ledger::test
