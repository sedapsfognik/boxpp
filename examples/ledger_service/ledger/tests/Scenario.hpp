#pragma once

// A random but reproducible stream of business operations through the templates. Used by the
// property tests (invariants hold after any sequence) and by the differential test (PostgreSQL storage
// produces exactly the same balances as the in-memory oracle). Every operation is a request model,
// as a client sends it, through its template; the hand settlement, which has no endpoint, is built
// from its model.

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
#include "TestSupport.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "WithdrawalReturnedValidator.hpp"
#include "WithdrawalWithheldValidator.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ledger::test
{

struct ScenarioStats
{
  std::map<PostingResult, std::uint64_t> results = {};
  std::uint64_t steps                            = 0;
};

class Scenario
{
public:
  Scenario(Ledger& ledger, const std::uint32_t seed, const std::uint32_t players = 8) noexcept
    : ledger_(ledger)
    , rng_(seed)
    , players_(players == 0 ? 1 : players)
  {
  }

  ScenarioStats run(const std::uint64_t steps) noexcept
  {
    ScenarioStats st;
    for (std::uint64_t i = 0; i < steps; ++i)
    {
      const PostingResult r = step(i);
      st.results.try_emplace(r, 0).first->second++;
      st.steps++;
    }
    return st;
  }

private:
  // A random element, or nullptr when there is none (no draw then).
  template<class Container>
  const typename Container::value_type* pick(const Container& c) noexcept
  {
    return c.empty() ? nullptr : boxpp::elementAt(c, rng_() % c.size());
  }

  std::uint64_t player() noexcept
  {
    return rng_() % players_ + 1;
  }

  Amount amount(const std::uint64_t max) noexcept
  {
    return static_cast<Amount>(rng_() % max) + 1;
  }

  MoneyConfig randomMoneyConfig() noexcept
  {
    return rng_() % 4 == 0 ? kUsd : kEur;
  }

  static std::string id(const char* p, const std::uint64_t i) noexcept
  {
    return std::string(p) + std::to_string(i);
  }

  PostingResult post(const Result<JournalEntrySpec>& s) noexcept
  {
    if (!s.value)
    {
      return PostingResult::Invalid;
    }
    const auto out = ledger_.post(*s.value);
    if (out.result() == PostingResult::Posted && out.journal_entry_id())
    {
      posted_.push_back(*out.journal_entry_id());
      if (rng_() % 8 == 0)
      {
        replay_.push_back(*s.value);
      }
    }
    return out.result();
  }

  // A request of type V from its JSON fields (without the braces).
  template<class V>
  static ModelOf<V> req(const std::string& fields) noexcept
  {
    return request<V>("{" + fields + "}");
  }

  static std::string text(const char* name, const std::string& value) noexcept
  {
    return std::string("\"") + name + "\":\"" + value + "\"";
  }

  static std::string number(const char* name, const std::uint64_t value) noexcept
  {
    return std::string("\"") + name + "\":" + std::to_string(value);
  }

  static std::string fundsField(const char* name, const MoneyConfig& moneyConfig, const Amount amount) noexcept
  {
    return std::string("\"") + name + "\":" + fundsJson(moneyConfig, amount);
  }

  // A payment's fields (Payment): what a withdrawal's every step names, whatever its request.
  static std::string payment(const std::uint64_t player,
                             const MoneyConfig& moneyConfig,
                             const Amount amount,
                             const ledger_api::PaymentProvider provider,
                             const std::string& transactionId) noexcept
  {
    return number("player_id", player) + "," + fundsField("funds", moneyConfig, amount) + "," + number("provider", ledger_api::toInt(provider)) + "," +
           text("transaction_id", transactionId);
  }

  // The fields every player operation starts with (PlayerOperationWithReason).
  static std::string operation(const std::uint64_t player, const std::string& key, const UpdateBalanceReason reason) noexcept
  {
    return number("player_id", player) + "," + text("idempotency_key", key) + "," + number("reason_id", ledger_api::toInt(reason));
  }

  // A casino round's fields (CasinoRound).
  std::string casinoRound(const std::uint64_t player, const std::string& roundId, const std::string& txId, const UpdateBalanceReason reason) const noexcept
  {
    const auto bonus = bonusOf(player);
    return number("player_id", player) + "," + text("aggregator_id", "slotegrator") + "," + text("round_id", roundId) + "," + text("aggregator_tx_id", txId) +
           (bonus ? "," + text("bonus_id", *bonus) : std::string()) + "," + number("reason_id", ledger_api::toInt(reason));
  }

  // A hand between seated players `a` and `b` at `table`: one pot, `b` wins it.
  PostingResult hand(const std::string& table, const std::string& handId, const std::uint64_t a, const std::uint64_t b) noexcept
  {
    const Amount ca   = amount(30);
    const Amount cb   = amount(30);
    const Amount rake = (ca + cb) / 20;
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
                                       .player_id = strong<PlayerId>(a),
                                       .amount    = strong<PositiveCents>(ca),
                            }),
                                     make<PotContributionValidator>({
                                       .player_id = strong<PlayerId>(b),
                                       .amount    = strong<PositiveCents>(cb),
                            })},
                   .winners       = {make<PotWinnerValidator>({
                           .player_id = strong<PlayerId>(b),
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

  PostingResult step(const std::uint64_t i) noexcept
  {
    using namespace templates;
    // Every draw is its own statement, in the order the old argument structs drew them: the order of
    // a `+` chain's operands is unspecified.
    switch (rng_() % 16)
    {
      case 0:
      case 1:
      {
        const MoneyConfig moneyConfig   = randomMoneyConfig();
        const std::uint64_t p           = player();
        const Amount a                  = amount(500);
        const auto provider             = rng_() % 2 ? ledger_api::PaymentProvider::Skrill : ledger_api::PaymentProvider::MuchBetter;
        const std::optional<Amount> fee = rng_() % 3 == 0 ? std::optional<Amount>(amount(5)) : std::nullopt;
        const auto extras = fee ? std::optional<DepositExtras>(make<DepositExtrasValidator>({.house_absorbed_fee = funds(moneyConfig, *fee)})) : std::nullopt;
        return post(deposit::approved(req<DepositApprovedValidator>(payment(p, moneyConfig, a, provider, uuid(1000000 + i))), extras));
      }
      case 2:
      {
        const std::uint64_t p         = player();
        const MoneyConfig moneyConfig = randomMoneyConfig();
        const Amount a                = amount(200);
        const std::string w{payment(p, moneyConfig, a, ledger_api::PaymentProvider::Skrill, uuid(2000000 + i))};
        pendingWithdrawals_.push_back(w);
        return post(withdrawal::requested(req<WithdrawalRequestedValidator>(w)));
      }
      case 3:
      {
        const auto* const picked = pick(pendingWithdrawals_);
        if (!picked)
        {
          return PostingResult::Invalid;
        }
        const std::string w = *picked;
        switch (rng_() % 3)
        {
          case 0:
            return post(withdrawal::paid(req<WithdrawalPaidValidator>(w)));
          case 1:
            return post(withdrawal::returned(
              req<WithdrawalReturnedValidator>(w + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalCancelByPlayer)))));
          default:
            return post(withdrawal::withheld(
              req<WithdrawalWithheldValidator>(w + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalDeclineByPrm)))));
        }
      }
      case 4:
      {
        const std::uint64_t p         = player();
        const MoneyConfig moneyConfig = randomMoneyConfig();
        const Amount a                = amount(100);
        return post(deposit::chargedBack(req<DepositChargedBackValidator>(
          payment(p, moneyConfig, a, ledger_api::PaymentProvider::MuchBetter, uuid(3000000 + i)) + "," + text("provider_status", "cb"))));
      }
      case 5:
      {
        const std::uint64_t from      = player();
        const std::uint64_t to        = player();
        const MoneyConfig moneyConfig = randomMoneyConfig();
        const Amount a                = amount(100);
        return post(p2p::transferred(req<P2pTransferredValidator>(number("from_player_id", from) + "," + number("to_player_id", to) + "," +
                                                                  fundsField("funds", moneyConfig, a) + "," + text("idempotency_key", id("p2p", i)))));
      }
      case 6:
      {
        const std::uint64_t p         = player();
        const MoneyConfig moneyConfig = randomMoneyConfig();
        const Amount a                = amount(50);
        return post(promo::credited(req<PromoCreditedValidator>(operation(p, id("promo", i), UpdateBalanceReason::ReferralBonus) + "," +
                                                                text("campaign_id", "camp") + "," + fundsField("funds", moneyConfig, a))));
      }
      case 7:
      {
        const std::uint64_t p   = player();
        const std::string table = "tbl" + std::to_string(rng_() % 3);
        const Amount chips      = amount(200);
        const auto r = post(poker::boughtIn(req<PokerBoughtInValidator>(operation(p, id("bi", i), UpdateBalanceReason::Rebuy) + "," + text("table_id", table) +
                                                                        "," + fundsField("funds", kEur, chips))));
        if (r == PostingResult::Posted)
        {
          tables_.insert({p, table});
        }
        return r;
      }
      case 8:
      {
        // A hand between two seated players at the same table.
        std::vector<std::uint64_t> seated;
        const std::string table = "tbl" + std::to_string(rng_() % 3);
        for (const auto& [p, t] : tables_)
        {
          if (t == table)
          {
            seated.push_back(p);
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
        return hand(table, id("hand", i), *pickedA, *pickedB);
      }
      case 9:
      {
        if (tables_.empty())
        {
          return PostingResult::Invalid;
        }
        const auto it = std::next(tables_.begin(), static_cast<std::int64_t>(rng_() % tables_.size()));
        const auto r  = post(poker::cashedOut(req<PokerCashedOutValidator>(operation(it->first, id("co", i), UpdateBalanceReason::Cashout) + "," +
                                                                          text("table_id", it->second) + ",\"money_config\":" + moneyJson(kEur))));
        tables_.erase(it);
        return r;
      }
      case 10:
      {
        const std::uint64_t p = player();
        const std::string b   = id("bonus", i);
        const std::string d   = uuid(4000000 + i);
        const Amount reserve  = amount(20);
        const auto reserved   = post(casino::depositReserved(
          req<CasinoDepositReservedValidator>(number("player_id", p) + "," + text("deposit_id", d) + "," + fundsField("funds", kEur, reserve))));
        if (reserved != PostingResult::Posted)
        {
          return reserved;
        }
        const Amount cap = amount(100);
        const auto activated =
          post(casino::bonusActivated(req<CasinoBonusActivatedValidator>(number("player_id", p) + "," + text("bonus_id", b) + "," + text("deposit_id", d) +
                                                                         ",\"money_config\":" + moneyJson(kEur) + "," + fundsField("cashout_cap", kEur, cap))));
        if (activated == PostingResult::Posted)
        {
          bonuses_.push_back({p, b});
        }
        return activated;
      }
      case 11:
      case 12:
      {
        // Not replayed: a bet is posted straight, as the old stream did.
        const std::uint64_t p = player();
        const Amount a        = amount(40);
        const auto out        = ledger_.post(casino::betPlaced(
          req<CasinoBetPlacedValidator>(casinoRound(p, id("round", i), id("bet", i), UpdateBalanceReason::CasinoBet) + "," + fundsField("stake", kEur, a))));
        if (out.result() == PostingResult::Posted && out.journal_entry_id())
        {
          posted_.push_back(*out.journal_entry_id());
        }
        return out.result();
      }
      case 13:
      {
        const std::uint64_t p = player();
        const Amount a        = amount(30);
        return post(casino::winPaid(
          req<CasinoWinPaidValidator>(casinoRound(p, id("round", i), id("win", i), UpdateBalanceReason::CasinoWin) + "," + fundsField("funds", kEur, a))));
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
        const auto r = ledger_.post(*replayed).result();
        EXPECT_EQ(r, PostingResult::AlreadyPosted) << "replay was not idempotent";
        return r;
      }
    }
  }

  // The live bonus of a player, if the scenario activated one.
  std::optional<std::string> bonusOf(const std::uint64_t player) const noexcept
  {
    for (const auto& [p, b] : bonuses_)
    {
      if (p == player)
      {
        return b;
      }
    }
    return std::nullopt;
  }

  Ledger& ledger_;
  std::mt19937 rng_;
  std::uint32_t players_;
  std::vector<JournalEntryId> posted_;
  std::vector<JournalEntrySpec> replay_;
  std::vector<std::string> pendingWithdrawals_; // each requested withdrawal's payment fields (Payment), whatever request takes them
  std::set<std::pair<std::uint64_t, std::string>> tables_;
  std::vector<std::pair<std::uint64_t, std::string>> bonuses_;
};

} // namespace ledger::test
