#pragma once

// A random but reproducible stream of business operations through the templates. Used by the
// property tests (invariants hold after any sequence) and by the differential test (PostgreSQL storage
// produces exactly the same balances as the in-memory oracle).

#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "DepositApprovedValidator.hpp"
#include "DepositChargedBackValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "WithdrawalReturnedValidator.hpp"
#include "WithdrawalWithheldValidator.hpp"
#include "ledger/templates/casino.h"
#include "ledger/templates/other.h"
#include "ledger/templates/payments.h"
#include "ledger/templates/poker.h"
#include "test_support.h"

#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace ledger::test
{

struct ScenarioStats
{
  std::map<PostingResult, int> results;
  int steps = 0;
};

class Scenario
{
public:
  Scenario(Ledger& ledger, std::uint32_t seed, int players = 8) : ledger_(ledger), rng_(seed), players_(players)
  {
  }

  ScenarioStats run(int steps)
  {
    ScenarioStats st;
    for (int i = 0; i < steps; ++i)
    {
      PostingResult r = step(i);
      st.results.try_emplace(r, 0).first->second++;
      st.steps++;
    }
    return st;
  }

private:
  // A random element, or nullptr when there is none (no draw then).
  template<class Container>
  const typename Container::value_type* pick(const Container& c)
  {
    return c.empty() ? nullptr : boxpp::elementAt(c, rng_() % c.size());
  }

  OwnerId player()
  {
    return rng_() % players_ + 1;
  }

  Amount amount(Amount max)
  {
    return static_cast<Amount>(rng_() % max) + 1;
  }

  Unit unit()
  {
    return rng_() % 4 == 0 ? kUsd : kEur;
  }

  std::string id(const char* p, int i)
  {
    return std::string(p) + std::to_string(i);
  }

  PostingResult post(const Result<JournalEntrySpec>& s)
  {
    return s.ok() ? post(*s.value) : PostingResult::Invalid;
  }

  PostingResult post(const JournalEntrySpec& s)
  {
    auto out = ledger_.post(s);
    if (out.result == PostingResult::Posted)
    {
      posted_.push_back(out.entryId);
      if (rng_() % 8 == 0)
      {
        replay_.push_back(s);
      }
    }
    return out.result;
  }

  // A request of type V from its JSON fields (without the braces).
  template<class V>
  static auto req(const std::string& fields)
  {
    return request<V>("{" + fields + "}");
  }

  static std::string text(const char* name, const std::string& value)
  {
    return std::string("\"") + name + "\":\"" + value + "\"";
  }

  static std::string number(const char* name, const std::uint64_t value)
  {
    return std::string("\"") + name + "\":" + std::to_string(value);
  }

  static std::string money(const char* name, const Unit& unit, const Amount amount)
  {
    return std::string("\"") + name + "\":" + fundsJson(unit, amount);
  }

  // A payment's fields (Payment): what a withdrawal's every step names, whatever its request.
  static std::string payment(OwnerId player, const Unit& unit, Amount amount, ledger_api::PaymentProvider provider, const std::string& transactionId)
  {
    return number("player_id", player) + "," + money("funds", unit, amount) + "," + number("provider", ledger_api::toInt(provider)) + "," +
           text("transaction_id", transactionId);
  }

  // The fields every player operation starts with (PlayerOperationWithReason).
  static std::string operation(OwnerId player, const std::string& key, UpdateBalanceReason reason)
  {
    return number("player_id", player) + "," + text("idempotency_key", key) + "," + number("reason_id", ledger_api::toInt(reason));
  }

  // A casino round's fields (CasinoRound).
  std::string casinoRound(OwnerId player, const std::string& roundId, const std::string& txId, UpdateBalanceReason reason) const
  {
    const auto bonus = bonusOf(player);
    return number("player_id", player) + "," + text("aggregator_id", "slotegrator") + "," + text("round_id", roundId) + "," + text("aggregator_tx_id", txId) +
           (bonus ? "," + text("bonus_id", *bonus) : std::string()) + "," + number("reason_id", ledger_api::toInt(reason));
  }

  PostingResult step(int i)
  {
    using namespace templates;
    const auto m = meta();
    // Every draw is its own statement, in the order the old argument structs drew them: the order of
    // a `+` chain's operands is unspecified.
    const std::uint64_t n = static_cast<std::uint64_t>(i);
    switch (rng_() % 16)
    {
      case 0:
      case 1:
      {
        const Unit u                    = unit();
        const OwnerId p                 = player();
        const Amount a                  = amount(500);
        const auto provider             = rng_() % 2 ? ledger_api::PaymentProvider::Skrill : ledger_api::PaymentProvider::MuchBetter;
        const std::optional<Amount> fee = rng_() % 3 == 0 ? std::optional<Amount>(amount(5)) : std::nullopt;
        const deposit::Extras extras{
          .houseAbsorbedFee = fee ? std::optional<ledger::Funds>(ledger::Funds{
                                      .unit   = u,
                                      .amount = *fee,
                                    })
                                  : std::nullopt,
        };
        return post(deposit::approved(m, req<DepositApprovedValidator>(payment(p, u, a, provider, uuid(1000000 + n))), extras));
      }
      case 2:
      {
        const OwnerId p = player();
        const Unit u    = unit();
        const Amount a  = amount(200);
        const std::string w{payment(p, u, a, ledger_api::PaymentProvider::Skrill, uuid(2000000 + n))};
        pendingWithdrawals_.push_back(w);
        return post(withdrawal::requested(m, req<WithdrawalRequestedValidator>(w)));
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
            return post(withdrawal::paid(m, req<WithdrawalPaidValidator>(w)));
          case 1:
            return post(withdrawal::returned(
              m, req<WithdrawalReturnedValidator>(w + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalCancelByPlayer)))));
          default:
            return post(withdrawal::withheld(
              m, req<WithdrawalWithheldValidator>(w + "," + number("reason_id", ledger_api::toInt(UpdateBalanceReason::WithdrawalDeclineByPrm)))));
        }
      }
      case 4:
      {
        const OwnerId p = player();
        const Unit u    = unit();
        const Amount a  = amount(100);
        return post(deposit::chargedBack(m,
                                         req<DepositChargedBackValidator>(payment(p, u, a, ledger_api::PaymentProvider::MuchBetter, uuid(3000000 + n)) + "," +
                                                                          text("provider_status", "cb"))));
      }
      case 5:
      {
        const OwnerId from = player();
        const OwnerId to   = player();
        const Unit u       = unit();
        const Amount a     = amount(100);
        return post(p2p::transferred(m,
                                     req<P2pTransferredValidator>(number("from_player_id", from) + "," + number("to_player_id", to) + "," +
                                                                  money("funds", u, a) + "," + text("idempotency_key", id("p2p", i)))));
      }
      case 6:
      {
        const OwnerId p = player();
        const Unit u    = unit();
        const Amount a  = amount(50);
        return post(promo::credited(m,
                                    req<PromoCreditedValidator>(operation(p, id("promo", i), UpdateBalanceReason::ReferralBonus) + "," +
                                                                text("campaign_id", "camp") + "," + money("funds", u, a))));
      }
      case 7:
      {
        const OwnerId p         = player();
        const std::string table = "tbl" + std::to_string(rng_() % 3);
        const Amount chips      = amount(200);
        const auto r            = post(poker::boughtIn(m,
                                            req<PokerBoughtInValidator>(operation(p, id("bi", i), UpdateBalanceReason::Rebuy) + "," + text("table_id", table) +
                                                                        "," + money("funds", kEur, chips))));
        if (r == PostingResult::Posted)
        {
          tables_.insert({p, table});
        }
        return r;
      }
      case 8:
      {
        // A hand between two seated players at the same table.
        std::vector<OwnerId> seated;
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
        const OwnerId a   = *pickedA;
        const OwnerId b   = *pickedB;
        const Amount ca   = amount(30);
        const Amount cb   = amount(30);
        const Amount rake = (ca + cb) / 20;
        poker::HandSettlementArgs h;
        h.tableId        = table;
        h.handId         = id("hand", i);
        h.unit           = kEur;
        h.pots           = {poker::Pot{rake, {{a, ca}, {b, cb}}, {{b, 1}}}};
        const auto alloc = poker::allocateHand(h);
        if (!alloc.value)
        {
          return PostingResult::Invalid;
        }
        h.reportedNet  = alloc.value->net;
        h.reportedRake = rake;
        return post(poker::handSettled(m, h));
      }
      case 9:
      {
        if (tables_.empty())
        {
          return PostingResult::Invalid;
        }
        auto it      = std::next(tables_.begin(), rng_() % tables_.size());
        const auto r = post(poker::cashedOut(m,
                                             req<PokerCashedOutValidator>(operation(it->first, id("co", i), UpdateBalanceReason::Cashout) + "," +
                                                                          text("table_id", it->second) + ",\"money_config\":" + moneyJson(kEur))));
        tables_.erase(it);
        return r;
      }
      case 10:
      {
        const OwnerId p      = player();
        const std::string b  = id("bonus", i);
        const std::string d  = uuid(4000000 + n);
        const Amount reserve = amount(20);
        const auto reserved  = post(casino::depositReserved(
          m, req<CasinoDepositReservedValidator>(number("player_id", p) + "," + text("deposit_id", d) + "," + money("funds", kEur, reserve))));
        if (reserved != PostingResult::Posted)
        {
          return reserved;
        }
        const Amount cap = amount(100);
        const auto activated =
          post(casino::bonusActivated(m,
                                      req<CasinoBonusActivatedValidator>(number("player_id", p) + "," + text("bonus_id", b) + "," + text("deposit_id", d) +
                                                                         ",\"money_config\":" + moneyJson(kEur) + "," + money("cashout_cap", kEur, cap))));
        if (activated == PostingResult::Posted)
        {
          bonuses_.push_back({p, b});
        }
        return activated;
      }
      case 11:
      case 12:
      {
        const OwnerId p = player();
        const Amount a  = amount(40);
        const auto out  = ledger_.post(casino::betPlaced(
          m, req<CasinoBetPlacedValidator>(casinoRound(p, id("round", i), id("bet", i), UpdateBalanceReason::CasinoBet) + "," + money("stake", kEur, a))));
        if (out.result == PostingResult::Posted)
        {
          posted_.push_back(out.entryId);
        }
        return out.result;
      }
      case 13:
      {
        const OwnerId p = player();
        const Amount a  = amount(30);
        return post(casino::winPaid(
          m, req<CasinoWinPaidValidator>(casinoRound(p, id("round", i), id("win", i), UpdateBalanceReason::CasinoWin) + "," + money("funds", kEur, a))));
      }
      case 14:
      {
        const auto* const target = pick(posted_);
        if (!target)
        {
          return PostingResult::Invalid;
        }
        return ledger_.reverse(*target, UpdateBalanceReason::ManualBalanceEdit, "test").result;
      }
      default:
      {
        const auto* const replayed = pick(replay_);
        if (!replayed)
        {
          return PostingResult::Invalid;
        }
        const auto r = ledger_.post(*replayed).result;
        EXPECT_EQ(r, PostingResult::AlreadyPosted) << "replay was not idempotent";
        return r;
      }
    }
  }

  // The live bonus of a player, if the scenario activated one.
  std::optional<std::string> bonusOf(OwnerId player) const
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
  int players_;
  std::vector<JournalEntryId> posted_;
  std::vector<JournalEntrySpec> replay_;
  std::vector<std::string> pendingWithdrawals_; // each requested withdrawal's payment fields (Payment), whatever request takes them
  std::set<std::pair<OwnerId, std::string>> tables_;
  std::vector<std::pair<OwnerId, std::string>> bonuses_;
};

} // namespace ledger::test
