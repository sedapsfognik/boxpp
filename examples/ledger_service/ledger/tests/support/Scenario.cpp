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

namespace
{

// A hand at `table` with one pot of both stakes, less `rake`, won by `playerB`, and the per-player
// results the game server reports.
HandSettlement handSettlement(const std::string& table,
                              const std::string& handId,
                              const std::uint64_t playerA,
                              const std::uint64_t playerB,
                              const std::int64_t stakeA,
                              const std::int64_t stakeB,
                              const std::int64_t rake,
                              const std::vector<PlayerNet>& reported) noexcept
{
  return make<HandSettlementValidator>({
    .table_id      = strong<ledger_api::ExternalRefId>(table),
    .hand_id       = strong<ledger_api::ExternalRefId>(handId),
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
}

} // namespace

Scenario::Scenario(Ledger& ledger, const std::uint32_t seed, const std::uint32_t players) noexcept
  : ledger_(ledger)
  , random_(seed)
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
const typename Container::value_type* Scenario::pickRandom(const Container& container) noexcept
{
  return container.empty() ? nullptr : boxpp::elementAt(container, random_() % container.size());
}

std::uint64_t Scenario::randomPlayer() noexcept
{
  return random_() % players_ + 1;
}

std::int64_t Scenario::randomAmount(const std::uint64_t max) noexcept
{
  return static_cast<std::int64_t>(random_() % max) + 1;
}

MoneyConfig Scenario::randomMoneyConfig() noexcept
{
  return random_() % 4 == 0 ? kUsd : kEur;
}

std::string Scenario::stepId(const char* prefix, const std::uint64_t stepNumber) noexcept
{
  return std::string(prefix) + std::to_string(stepNumber);
}

PostingResult Scenario::post(const Result<JournalEntrySpec>& spec) noexcept
{
  if (!spec.value)
  {
    return PostingResult::Invalid;
  }
  const PostingOutcome outcome = ledger_.post(*spec.value);
  if (outcome.result() == PostingResult::Posted && outcome.journal_entry_id())
  {
    postedEntries_.push_back(*outcome.journal_entry_id());
    if (random_() % 8 == 0)
    {
      postedSpecs_.push_back(*spec.value);
    }
  }
  return outcome.result();
}

std::string Scenario::jsonObject(const std::string& fields) noexcept
{
  return "{" + fields + "}";
}

std::string Scenario::jsonText(const char* name, const std::string& value) noexcept
{
  return std::string("\"") + name + "\":\"" + value + "\"";
}

std::string Scenario::jsonNumber(const char* name, const std::uint64_t value) noexcept
{
  return std::string("\"") + name + "\":" + std::to_string(value);
}

std::string Scenario::jsonFunds(const char* name, const MoneyConfig& moneyConfig, const std::int64_t amount) noexcept
{
  return std::string("\"") + name + "\":" + fundsJson(moneyConfig, amount);
}

std::string Scenario::paymentFields(const std::uint64_t player,
                                    const MoneyConfig& moneyConfig,
                                    const std::int64_t amount,
                                    const ledger_api::PaymentProvider provider,
                                    const std::string& transactionId) noexcept
{
  return jsonNumber("player_id", player) + "," + jsonFunds("funds", moneyConfig, amount) + "," + jsonNumber("provider", ledger_api::toInt(provider)) + "," +
         jsonText("transaction_id", transactionId);
}

std::string Scenario::operationFields(const std::uint64_t player, const std::string& key, const UpdateBalanceReason reason) noexcept
{
  return jsonNumber("player_id", player) + "," + jsonText("idempotency_key", key) + "," + jsonNumber("reason_id", ledger_api::toInt(reason));
}

std::string
Scenario::casinoRoundFields(const std::uint64_t player, const std::string& roundId, const std::string& txId, const UpdateBalanceReason reason) const noexcept
{
  const std::optional<std::string> bonus = bonusOf(player);
  return jsonNumber("player_id", player) + "," + jsonText("aggregator_id", "slotegrator") + "," + jsonText("round_id", roundId) + "," +
         jsonText("aggregator_tx_id", txId) + (bonus ? "," + jsonText("bonus_id", *bonus) : std::string()) + "," +
         jsonNumber("reason_id", ledger_api::toInt(reason));
}

// Every random draw is its own statement, so the stream is the same on every compiler: the order in
// which a `+` chain's or a call's operands are evaluated is unspecified.
PostingResult Scenario::step(const std::uint64_t stepNumber) noexcept
{
  switch (random_() % 16)
  {
    case 0:
    case 1:
      return approveDeposit(stepNumber);
    case 2:
      return requestWithdrawal(stepNumber);
    case 3:
      return finishWithdrawal();
    case 4:
      return chargeBackDeposit(stepNumber);
    case 5:
      return transferP2p(stepNumber);
    case 6:
      return creditPromo(stepNumber);
    case 7:
      return buyIntoPoker(stepNumber);
    case 8:
      return playHandAtATable(stepNumber);
    case 9:
      return cashOutOfPoker(stepNumber);
    case 10:
      return activateBonus(stepNumber);
    case 11:
    case 12:
      return placeBet(stepNumber);
    case 13:
      return payWin(stepNumber);
    case 14:
      return reversePosted();
    default:
      return replayPosted();
  }
}

PostingResult Scenario::approveDeposit(const std::uint64_t stepNumber) noexcept
{
  const MoneyConfig moneyConfig              = randomMoneyConfig();
  const std::uint64_t player                 = randomPlayer();
  const std::int64_t amount                  = randomAmount(500);
  const ledger_api::PaymentProvider provider = random_() % 2 ? ledger_api::PaymentProvider::Skrill : ledger_api::PaymentProvider::MuchBetter;
  const std::optional<std::int64_t> fee      = random_() % 3 == 0 ? std::optional<std::int64_t>(randomAmount(5)) : std::nullopt;
  const std::optional<DepositExtras> extras =
    fee ? std::optional<DepositExtras>(make<DepositExtrasValidator>({.house_absorbed_fee = funds(moneyConfig, *fee)})) : std::nullopt;
  return post(templates::deposit::approved(
    request<DepositApprovedValidator>(jsonObject(paymentFields(player, moneyConfig, amount, provider, uuid(1000000 + stepNumber)))), extras));
}

PostingResult Scenario::requestWithdrawal(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player    = randomPlayer();
  const MoneyConfig moneyConfig = randomMoneyConfig();
  const std::int64_t amount     = randomAmount(200);
  const std::string withdrawal{paymentFields(player, moneyConfig, amount, ledger_api::PaymentProvider::Skrill, uuid(2000000 + stepNumber))};
  pendingWithdrawals_.push_back(withdrawal);
  return post(templates::withdrawal::requested(request<WithdrawalRequestedValidator>(jsonObject(withdrawal))));
}

PostingResult Scenario::finishWithdrawal() noexcept
{
  const std::string* const picked = pickRandom(pendingWithdrawals_);
  if (!picked)
  {
    return PostingResult::Invalid;
  }
  const std::string withdrawal = *picked;
  switch (random_() % 3)
  {
    case 0:
      return post(templates::withdrawal::paid(request<WithdrawalPaidValidator>(jsonObject(withdrawal))));
    case 1:
      return post(templates::withdrawal::returned(request<WithdrawalReturnedValidator>(
        jsonObject(withdrawal + "," + jsonNumber("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalCancelByPlayer))))));
    default:
      return post(templates::withdrawal::withheld(request<WithdrawalWithheldValidator>(
        jsonObject(withdrawal + "," + jsonNumber("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalDeclineByPrm))))));
  }
}

PostingResult Scenario::chargeBackDeposit(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player    = randomPlayer();
  const MoneyConfig moneyConfig = randomMoneyConfig();
  const std::int64_t amount     = randomAmount(100);
  return post(templates::deposit::chargedBack(request<DepositChargedBackValidator>(
    jsonObject(paymentFields(player, moneyConfig, amount, ledger_api::PaymentProvider::MuchBetter, uuid(3000000 + stepNumber)) + "," +
               jsonText("provider_status", "cb")))));
}

PostingResult Scenario::transferP2p(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t from      = randomPlayer();
  const std::uint64_t to        = randomPlayer();
  const MoneyConfig moneyConfig = randomMoneyConfig();
  const std::int64_t amount     = randomAmount(100);
  return post(templates::p2p::transferred(
    request<P2pTransferredValidator>(jsonObject(jsonNumber("from_player_id", from) + "," + jsonNumber("to_player_id", to) + "," +
                                                jsonFunds("funds", moneyConfig, amount) + "," + jsonText("idempotency_key", stepId("p2p", stepNumber))))));
}

PostingResult Scenario::creditPromo(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player    = randomPlayer();
  const MoneyConfig moneyConfig = randomMoneyConfig();
  const std::int64_t amount     = randomAmount(50);
  return post(templates::promo::credited(
    request<PromoCreditedValidator>(jsonObject(operationFields(player, stepId("promo", stepNumber), UpdateBalanceReason::ReferralBonus) + "," +
                                               jsonText("campaign_id", "camp") + "," + jsonFunds("funds", moneyConfig, amount)))));
}

PostingResult Scenario::buyIntoPoker(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player = randomPlayer();
  const std::string table    = "tbl" + std::to_string(random_() % 3);
  const std::int64_t chips   = randomAmount(200);
  const PostingResult result =
    post(templates::poker::boughtIn(request<PokerBoughtInValidator>(jsonObject(operationFields(player, stepId("bi", stepNumber), UpdateBalanceReason::Rebuy) +
                                                                               "," + jsonText("table_id", table) + "," + jsonFunds("funds", kEur, chips)))));
  if (result == PostingResult::Posted)
  {
    tables_.insert({player, table});
  }
  return result;
}

PostingResult Scenario::playHandAtATable(const std::uint64_t stepNumber) noexcept
{
  std::vector<std::uint64_t> seated;
  const std::string table = "tbl" + std::to_string(random_() % 3);
  for (const auto& [player, seatedTable] : tables_)
  {
    if (seatedTable == table)
    {
      seated.push_back(player);
    }
  }
  if (seated.size() < 2)
  {
    return PostingResult::Invalid;
  }
  const std::uint64_t* const playerA = pickRandom(seated);
  const std::uint64_t* const playerB = pickRandom(seated);
  if (!playerA || !playerB || *playerA == *playerB)
  {
    return PostingResult::Invalid;
  }
  return playHand(table, stepId("hand", stepNumber), *playerA, *playerB);
}

PostingResult Scenario::playHand(const std::string& table, const std::string& handId, const std::uint64_t playerA, const std::uint64_t playerB) noexcept
{
  const std::int64_t stakeA               = randomAmount(30);
  const std::int64_t stakeB               = randomAmount(30);
  const std::int64_t rake                 = (stakeA + stakeB) / 20;
  const Result<HandAllocation> allocation = templates::poker::allocateHand(handSettlement(table, handId, playerA, playerB, stakeA, stakeB, rake, {}));
  if (!allocation.value)
  {
    return PostingResult::Invalid;
  }
  return post(templates::poker::handSettled(handSettlement(table, handId, playerA, playerB, stakeA, stakeB, rake, allocation.value->nets())));
}

PostingResult Scenario::cashOutOfPoker(const std::uint64_t stepNumber) noexcept
{
  if (tables_.empty())
  {
    return PostingResult::Invalid;
  }
  const auto seat             = std::next(tables_.begin(), static_cast<std::int64_t>(random_() % tables_.size()));
  const auto& [player, table] = *seat;
  const PostingResult result  = post(
    templates::poker::cashedOut(request<PokerCashedOutValidator>(jsonObject(operationFields(player, stepId("co", stepNumber), UpdateBalanceReason::Cashout) +
                                                                            "," + jsonText("table_id", table) + ",\"money_config\":" + moneyJson(kEur)))));
  tables_.erase(seat);
  return result;
}

PostingResult Scenario::activateBonus(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player   = randomPlayer();
  const std::string bonusId    = stepId("bonus", stepNumber);
  const std::string depositId  = uuid(4000000 + stepNumber);
  const std::int64_t reserve   = randomAmount(20);
  const PostingResult reserved = post(templates::casino::depositReserved(request<CasinoDepositReservedValidator>(
    jsonObject(jsonNumber("player_id", player) + "," + jsonText("deposit_id", depositId) + "," + jsonFunds("funds", kEur, reserve)))));
  if (reserved != PostingResult::Posted)
  {
    return reserved;
  }
  const std::int64_t cap        = randomAmount(100);
  const PostingResult activated = post(templates::casino::bonusActivated(request<CasinoBonusActivatedValidator>(
    jsonObject(jsonNumber("player_id", player) + "," + jsonText("bonus_id", bonusId) + "," + jsonText("deposit_id", depositId) +
               ",\"money_config\":" + moneyJson(kEur) + "," + jsonFunds("cashout_cap", kEur, cap)))));
  if (activated == PostingResult::Posted)
  {
    bonuses_.push_back({player, bonusId});
  }
  return activated;
}

// Not through post(): a bet is never replayed.
PostingResult Scenario::placeBet(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player   = randomPlayer();
  const std::int64_t stake     = randomAmount(40);
  const PostingOutcome outcome = ledger_.post(templates::casino::betPlaced(request<CasinoBetPlacedValidator>(
    jsonObject(casinoRoundFields(player, stepId("round", stepNumber), stepId("bet", stepNumber), UpdateBalanceReason::CasinoBet) + "," +
               jsonFunds("stake", kEur, stake)))));
  if (outcome.result() == PostingResult::Posted && outcome.journal_entry_id())
  {
    postedEntries_.push_back(*outcome.journal_entry_id());
  }
  return outcome.result();
}

PostingResult Scenario::payWin(const std::uint64_t stepNumber) noexcept
{
  const std::uint64_t player = randomPlayer();
  const std::int64_t amount  = randomAmount(30);
  return post(templates::casino::winPaid(request<CasinoWinPaidValidator>(
    jsonObject(casinoRoundFields(player, stepId("round", stepNumber), stepId("win", stepNumber), UpdateBalanceReason::CasinoWin) + "," +
               jsonFunds("funds", kEur, amount)))));
}

PostingResult Scenario::reversePosted() noexcept
{
  const JournalEntryId* const target = pickRandom(postedEntries_);
  if (!target)
  {
    return PostingResult::Invalid;
  }
  return ledger_.reverse(*target, UpdateBalanceReason::ManualBalanceEdit, strong<Actor>("test")).result();
}

PostingResult Scenario::replayPosted() noexcept
{
  const JournalEntrySpec* const replayed = pickRandom(postedSpecs_);
  if (!replayed)
  {
    return PostingResult::Invalid;
  }
  const PostingResult result = ledger_.post(*replayed).result();
  EXPECT_EQ(result, PostingResult::AlreadyPosted) << "replay was not idempotent";
  return result;
}

std::optional<std::string> Scenario::bonusOf(const std::uint64_t player) const noexcept
{
  for (const auto& [bonusPlayer, bonusId] : bonuses_)
  {
    if (bonusPlayer == player)
    {
      return bonusId;
    }
  }
  return std::nullopt;
}

// The containers the scenario draws from.
template const std::string* Scenario::pickRandom(const std::vector<std::string>&) noexcept;
template const std::uint64_t* Scenario::pickRandom(const std::vector<std::uint64_t>&) noexcept;
template const JournalEntryId* Scenario::pickRandom(const std::vector<JournalEntryId>&) noexcept;
template const JournalEntrySpec* Scenario::pickRandom(const std::vector<JournalEntrySpec>&) noexcept;

} // namespace ledger::test
