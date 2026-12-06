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

  PostingResult step(int i)
  {
    using namespace templates;
    const auto m = meta();
    switch (rng_() % 16)
    {
      case 0:
      case 1:
      {
        const Unit u = unit();
        const payments::DepositArgs d{
          .player = player(),
          .funds =
            Funds{
              .unit   = u,
              .amount = amount(500),
            },
          .provider         = rng_() % 2 ? "pp-a" : "pp-b",
          .transactionUuid  = id("dep", i),
          .houseAbsorbedFee = rng_() % 3 == 0 ? std::optional<Funds>(Funds{
                                                  .unit   = u,
                                                  .amount = amount(5),
                                                })
                                              : std::nullopt,
        };
        return post(payments::depositApprove(m, d));
      }
      case 2:
      {
        const payments::WithdrawalArgs w{
          .player = player(),
          .funds =
            Funds{
              .unit   = unit(),
              .amount = amount(200),
            },
          .provider        = "pp-a",
          .transactionUuid = id("wd", i),
        };
        pendingWithdrawals_.push_back(w);
        return post(payments::withdrawalRequest(m, w));
      }
      case 3:
      {
        if (pendingWithdrawals_.empty())
        {
          return PostingResult::Invalid;
        }
        const auto w = pendingWithdrawals_[rng_() % pendingWithdrawals_.size()];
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
        const payments::ChargebackArgs c{
          .player = player(),
          .funds =
            Funds{
              .unit   = unit(),
              .amount = amount(100),
            },
          .provider        = "pp-b",
          .transactionUuid = id("cb", i),
          .providerStatus  = "cb",
        };
        return post(payments::chargeback(m, c));
      }
      case 5:
        return post(promo::p2pTransfer(m,
                                       player(),
                                       player(),
                                       Funds{
                                         .unit   = unit(),
                                         .amount = amount(100),
                                       },
                                       id("p2p", i)));
      case 6:
        return post(promo::credit(m,
                                  player(),
                                  "camp",
                                  Funds{
                                    .unit   = unit(),
                                    .amount = amount(50),
                                  },
                                  id("promo", i)));
      case 7:
      {
        OwnerId p         = player();
        std::string table = "tbl" + std::to_string(rng_() % 3);
        Amount chips      = amount(200);
        auto r            = post(poker::buyIn(m,
                                   p,
                                   table,
                                   Funds{
                                                .unit   = kEur,
                                                .amount = chips,
                                   },
                                   id("bi", i)));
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
        std::string table = "tbl" + std::to_string(rng_() % 3);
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
        OwnerId a = seated[rng_() % seated.size()], b = seated[rng_() % seated.size()];
        if (a == b)
        {
          return PostingResult::Invalid;
        }
        Amount ca = amount(30), cb = amount(30);
        Amount rake = (ca + cb) / 20;
        poker::HandSettlementArgs h;
        h.tableId      = table;
        h.handId       = id("hand", i);
        h.unit         = kEur;
        h.pots         = {poker::Pot{rake, {{a, ca}, {b, cb}}, {{b, 1}}}};
        auto alloc     = poker::allocateHand(h);
        h.reportedNet  = alloc.value->net;
        h.reportedRake = rake;
        auto spec      = poker::settleHand(m, h);
        return post(*spec.value);
      }
      case 9:
      {
        if (tables_.empty())
        {
          return PostingResult::Invalid;
        }
        auto it = std::next(tables_.begin(), rng_() % tables_.size());
        auto r  = post(poker::cashout(m, it->first, kEur, it->second, id("co", i)));
        tables_.erase(it);
        return r;
      }
      case 10:
      {
        OwnerId p     = player();
        std::string b = id("bonus", i);
        bonuses_.push_back({p, b});
        const Amount restricted = rng_() % 2 ? amount(20) : 0;
        const casino::ActivateArgs a{
          .bonus =
            {
              .player  = p,
              .unit    = kEur,
              .bonusId = b,
            },
          .campaign = "casino-welcome",
          .bonusAmount =
            Funds{
              .unit   = kEur,
              .amount = amount(100),
            },
          .wagerRequirement = amount(150),
          .restrictedAmount = restricted > 0 ? std::optional<Funds>(Funds{
                                                 .unit   = kEur,
                                                 .amount = restricted,
                                               })
                                             : std::nullopt,
        };
        return post(casino::bonusActivate(m, a));
      }
      case 11:
      case 12:
      {
        const OwnerId p = player();
        const casino::BetArgs bet{
          .player         = p,
          .aggregator     = "slotegrator",
          .roundId        = id("round", i),
          .aggregatorTxId = id("bet", i),
          .stake =
            Funds{
              .unit   = kEur,
              .amount = amount(40),
            },
          .bonusId              = bonusOf(p),
          .completionCashoutCap = rng_() % 2 ? amount(50) : -1,
        };
        const auto out = ledger_.post(casino::bet(m, bet));
        if (out.result == PostingResult::Posted)
        {
          posted_.push_back(out.entryId);
        }
        return out.result;
      }
      case 13:
      {
        const OwnerId p      = player();
        const auto bonus     = bonusOf(p);
        const Amount real    = amount(30) - 1;
        const Amount inBonus = bonus ? amount(30) : 0;
        const casino::WinArgs w{
          .player         = p,
          .aggregator     = "slotegrator",
          .roundId        = id("round", i),
          .aggregatorTxId = id("win", i),
          .realAmount =
            Funds{
              .unit   = kEur,
              .amount = real + inBonus == 0 ? 1 : real,
            },
          .bonusAmount =
            Funds{
              .unit   = kEur,
              .amount = inBonus,
            },
          .bonusId  = bonus,
          .ifClosed = rng_() % 2 ? casino::ClosedBonusRoute::Completed : casino::ClosedBonusRoute::Dead,
        };
        return post(casino::win(m, w));
      }
      case 14:
      {
        if (posted_.empty())
        {
          return PostingResult::Invalid;
        }
        JournalEntryId target = posted_[rng_() % posted_.size()];
        return ledger_.reverse(target, UpdateBalanceReason::ManualBalanceEdit, "test").result;
      }
      default:
      {
        if (replay_.empty())
        {
          return PostingResult::Invalid;
        }
        const auto r = ledger_.post(replay_[rng_() % replay_.size()]).result;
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
  std::vector<templates::payments::WithdrawalArgs> pendingWithdrawals_;
  std::set<std::pair<OwnerId, std::string>> tables_;
  std::vector<std::pair<OwnerId, std::string>> bonuses_;
};

} // namespace ledger::test
