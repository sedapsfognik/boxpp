#pragma once

// A random but reproducible stream of business operations through the templates. Used by the
// property tests (invariants hold after any sequence) and by the differential test (PostgreSQL storage
// produces exactly the same balances as the in-memory oracle).

#include "ledger/templates/casino.h"
#include "ledger/templates/other.h"
#include "ledger/templates/payments.h"
#include "ledger/templates/poker.h"
#include "test_support.h"

#include <map>
#include <random>
#include <string>
#include <vector>

namespace ledger::test
{

struct ScenarioStats
{
  std::map<PostResult, int> results;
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
      PostResult r = step(i);
      st.results[r]++;
      st.steps++;
    }
    return st;
  }

private:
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

  PostResult post(const JournalEntrySpec& s)
  {
    auto out = ledger_.post(s);
    if (out.result == PostResult::Posted)
    {
      posted_.push_back(out.entryId);
      if (rng_() % 8 == 0)
        replay_.push_back(s);
    }
    return out.result;
  }

  PostResult step(int i)
  {
    using namespace templates;
    const auto m = meta();
    switch (rng_() % 16)
    {
      case 0:
      case 1:
      {
        payments::DepositArgs d{ player(), unit(), rng_() % 2 ? "pp-a" : "pp-b", amount(500), id("dep", i) };
        d.houseAbsorbedFee = rng_() % 3 == 0 ? amount(5) : 0;
        return post(payments::depositApprove(m, d));
      }
      case 2:
      {
        payments::WithdrawalArgs w{ player(), unit(), "pp-a", amount(200), id("wd", i) };
        pendingWithdrawals_.push_back(w);
        return post(payments::withdrawalRequest(m, w));
      }
      case 3:
      {
        if (pendingWithdrawals_.empty())
          return PostResult::Invalid;
        auto w = pendingWithdrawals_[rng_() % pendingWithdrawals_.size()];
        switch (rng_() % 3)
        {
          case 0:
            return post(payments::withdrawalPaid(m, w));
          case 1:
            return post(payments::withdrawalReturn(m, w));
          default:
            return post(payments::withdrawalWithhold(m, w));
        }
      }
      case 4:
      {
        payments::ChargebackArgs c{ player(), unit(), "pp-b", amount(100), id("cb", i), "cb" };
        return post(payments::chargeback(m, c));
      }
      case 5:
        return post(promo::p2pTransfer(m, player(), player(), unit(), amount(100), id("p2p", i)));
      case 6:
        return post(promo::credit(m, player(), unit(), "camp", amount(50), id("promo", i)));
      case 7:
      {
        OwnerId p         = player();
        std::string table = "tbl" + std::to_string(rng_() % 3);
        Amount chips      = amount(200);
        auto r            = post(poker::buyIn(m, p, kEur, table, chips, id("bi", i)));
        if (r == PostResult::Posted)
          tables_.insert({ p, table });
        return r;
      }
      case 8:
      {
        // A hand between two seated players at the same table.
        std::vector<OwnerId> seated;
        std::string table = "tbl" + std::to_string(rng_() % 3);
        for (const auto& [p, t] : tables_)
        {
          if (t == table)
            seated.push_back(p);
        }
        if (seated.size() < 2)
          return PostResult::Invalid;
        OwnerId a = seated[rng_() % seated.size()], b = seated[rng_() % seated.size()];
        if (a == b)
          return PostResult::Invalid;
        Amount ca = amount(30), cb = amount(30);
        Amount rake = (ca + cb) / 20;
        poker::HandSettlementArgs h;
        h.tableId      = table;
        h.handId       = id("hand", i);
        h.unit         = kEur;
        h.pots         = { poker::Pot{ rake, { { a, ca }, { b, cb } }, { { b, 1 } } } };
        auto alloc     = poker::allocateHand(h);
        h.reportedNet  = alloc.value->net;
        h.reportedRake = rake;
        auto spec      = poker::settleHand(m, h);
        return post(*spec.value);
      }
      case 9:
      {
        if (tables_.empty())
          return PostResult::Invalid;
        auto it = std::next(tables_.begin(), rng_() % tables_.size());
        auto r  = post(poker::cashout(m, it->first, kEur, it->second, id("co", i)));
        tables_.erase(it);
        return r;
      }
      case 10:
      {
        OwnerId p     = player();
        std::string b = id("bonus", i);
        bonuses_.push_back({ p, b });
        casino::ActivateArgs a{ { p, kEur, b }, "casino-welcome", amount(100), amount(150), rng_() % 2 ? amount(20) : 0 };
        return post(casino::bonusActivate(m, a));
      }
      case 11:
      case 12:
      {
        casino::BetArgs bet;
        bet.player         = player();
        bet.unit           = kEur;
        bet.aggregator     = "slotegrator";
        bet.roundId        = id("round", i);
        bet.aggregatorTxId = id("bet", i);
        bet.stake          = amount(40);
        for (const auto& [p, b] : bonuses_)
        {
          if (p == bet.player)
            bet.bonusId = b;
        }
        bet.completionCashoutCap = rng_() % 2 ? amount(50) : -1;
        auto out                 = ledger_.post(casino::bet(m, bet));
        if (out.result == PostResult::Posted)
          posted_.push_back(out.entryId);
        return out.result;
      }
      case 13:
      {
        casino::WinArgs w;
        w.player         = player();
        w.unit           = kEur;
        w.aggregator     = "slotegrator";
        w.roundId        = id("round", i);
        w.aggregatorTxId = id("win", i);
        w.realAmount     = amount(30) - 1;
        for (const auto& [p, b] : bonuses_)
        {
          if (p == w.player)
            w.bonusId = b;
        }
        w.bonusAmount = w.bonusId ? amount(30) : 0;
        if (w.realAmount + w.bonusAmount == 0)
          w.realAmount = 1;
        w.ifClosed = rng_() % 2 ? casino::ClosedBonusRoute::Completed : casino::ClosedBonusRoute::Dead;
        return post(casino::win(m, w));
      }
      case 14:
      {
        if (posted_.empty())
          return PostResult::Invalid;
        JournalEntryId target = posted_[rng_() % posted_.size()];
        return ledger_.reverse(target, 99, "test").result;
      }
      default:
      {
        if (replay_.empty())
          return PostResult::Invalid;
        auto r = ledger_.post(replay_[rng_() % replay_.size()]).result;
        if (r != PostResult::AlreadyPosted)
          throw std::runtime_error("replay was not idempotent");
        return r;
      }
    }
  }

  Ledger& ledger_;
  std::mt19937 rng_;
  int players_;
  std::vector<JournalEntryId> posted_;
  std::vector<JournalEntrySpec> replay_;
  std::vector<templates::payments::WithdrawalArgs> pendingWithdrawals_;
  std::set<std::pair<OwnerId, std::string>> tables_;
  std::vector<std::pair<OwnerId, std::string>> bonuses_;
};

} // namespace ledger::test
