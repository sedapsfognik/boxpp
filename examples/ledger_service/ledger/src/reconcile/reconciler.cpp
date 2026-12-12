#include "ledger/reconcile/reconciler.h"

#include "ledger/core/checked.h"
#include "ledger/engine/ledger.h"
#include "ledger/storage/rows.h"

#include <map>
#include <set>

#include <boxpp/safe.hpp>

namespace ledger
{

bool ReconcileReport::clean() const noexcept
{
  return violations.empty() && !error;
}

Reconciler::Reconciler(const Catalog& catalog, StorageReader& storage) noexcept : catalog_(catalog), storage_(storage)
{
}

namespace
{
std::string toDecimal(__int128 v) noexcept
{
  if (v == 0)
  {
    return "0";
  }
  const bool negative = v < 0;
  std::string digits;
  for (__int128 x = negative ? -v : v; x > 0; x /= 10)
  {
    digits.insert(digits.begin(), static_cast<char>('0' + static_cast<std::int32_t>(x % 10)));
  }
  return negative ? "-" + digits : digits;
}

Unit unitOfSum(const UnitSum& s) noexcept
{
  return Unit{
    .moneyType = s.money_type(),
    .currency  = s.currency(),
  };
}

// A row the storage handed out that the reconciler can't read (a null model, an account without a
// money config): the storage broke its contract.
StorageFailure unreadable(const std::string& what) noexcept
{
  return storageFailure(StorageFault::Corrupt, what);
}
} // namespace

ReconcileReport Reconciler::run(const ReconcileOptions& opt) noexcept
{
  ReconcileReport r;
  const auto add = [&](const char* inv, std::uint64_t subject, std::string msg)
  {
    r.violations.push_back(Violation{
      .invariant = inv,
      .subject   = subject,
      .message   = std::move(msg),
    });
  };
  // A storage failure ends the run: the report says where.
  const auto stop = [&](const StorageFailure& f, const std::string& where)
  {
    r.error = "storage failed while " + where + ": " + f.message;
    return r;
  };

  // Per account: I2 (balance = chain), I3 (seq contiguous), I4 (no forbidden negative), I10 (shape),
  // closed accounts hold 0 (I7, generic form).
  std::map<AccountId, AccountKey> keys;
  for (AccountId after = 0;;)
  {
    const auto accounts = storage_.accountsAfter(after, opt.batch);
    if (!accounts.ok())
    {
      return stop(*accounts.failure, "reading accounts");
    }
    if (accounts.value.empty())
    {
      break;
    }
    for (const auto& row : accounts.value)
    {
      if (!row)
      {
        return stop(unreadable("an account row is missing"), "reading accounts");
      }
      const AccountId id          = row->id().value();
      const Seq accountSeq        = row->seq().value();
      const Amount accountBalance = row->balance().value();
      const bool accountOpen      = row->status() == ledger_api::AccountStatus::Open;
      const auto key              = rows::key(*row);
      if (!key)
      {
        return stop(unreadable("account " + std::to_string(id) + " has no money config"), "reading accounts");
      }
      after = id;
      keys.emplace(id, *key);
      ++r.accountsChecked;
      const std::uint64_t before = r.violations.size();
      const auto* const type     = catalog_.accountType(key->type);
      if (const auto e = catalog_.checkKeyShape(*key))
      {
        add("I10", id, *e);
      }
      const auto* const ownerType = type ? catalog_.ownerType(type->ownerType) : nullptr;
      if (ownerType && ownerType->hasOwnerId && opt.ownerExists && !opt.ownerExists(type->ownerType, key->owner))
      {
        add("I10", id, "owner " + std::to_string(key->owner) + " does not exist");
      }

      const auto checkpoint = storage_.checkpoint(id);
      if (!checkpoint.ok())
      {
        return stop(*checkpoint.failure, "reading a checkpoint");
      }
      const Seq verifiedSeq        = checkpoint.value ? checkpoint.value->verified_seq().value() : 0;
      const Amount verifiedBalance = checkpoint.value ? checkpoint.value->verified_balance().value() : 0;
      const auto postings          = storage_.postingsOf(id, verifiedSeq);
      if (!postings.ok())
      {
        return stop(*postings.failure, "reading postings");
      }
      Seq seq        = verifiedSeq;
      Amount balance = verifiedBalance;
      for (const auto& p : postings.value)
      {
        if (!p)
        {
          return stop(unreadable("a posting row of account " + std::to_string(id) + " is missing"), "reading postings");
        }
        const Seq postingSeq      = p->seq().value();
        const Amount balanceAfter = p->balance_after().value();
        ++r.postingsChecked;
        if (postingSeq != seq + 1)
        {
          add("I3", id, "seq gap or duplicate: expected " + std::to_string(seq + 1) + ", found " + std::to_string(postingSeq));
        }
        seq             = postingSeq;
        const auto next = checked::add(balance, p->amount().value());
        if (!next || balanceAfter != *next)
        {
          add("I2", id, "balance_after chain broken at seq " + std::to_string(postingSeq));
          balance = balanceAfter;
        }
        else
        {
          balance = *next;
        }
        if (type && !type->allowNegative && balanceAfter < 0)
        {
          add("I4", id, "negative balance at seq " + std::to_string(postingSeq));
        }
      }
      if (seq != accountSeq)
      {
        add("I3", id, "account seq " + std::to_string(accountSeq) + " != last posting " + std::to_string(seq));
      }
      if (balance != accountBalance)
      {
        add("I2", id, "running balance " + std::to_string(accountBalance) + " != sum of postings " + std::to_string(balance));
      }
      if (type && !type->allowNegative && accountBalance < 0)
      {
        add("I4", id, "negative running balance");
      }
      if (!accountOpen && accountBalance != 0)
      {
        add("I7", id, "closed account holds " + std::to_string(accountBalance));
      }

      if (opt.saveCheckpoints && r.violations.size() == before && accountSeq > verifiedSeq)
      {
        const auto cp = rows::checkpoint(id, accountSeq, accountBalance);
        if (!cp.value || !*cp.value)
        {
          return stop(unreadable(cp.error), "saving a checkpoint");
        }
        if (const auto f = storage_.saveCheckpoint(**cp.value))
        {
          return stop(*f, "saving a checkpoint");
        }
      }
    }
  }

  // Per entry: I1 (Σ = 0 per unit), I1b (two matching postings per transfer), I5 (no unit crossing).
  for (JournalEntryId after = opt.entriesAfter;;)
  {
    const auto entries = storage_.entriesAfter(after, opt.batch);
    if (!entries.ok())
    {
      return stop(*entries.failure, "reading journal entries");
    }
    if (entries.value.empty())
    {
      break;
    }
    for (const auto& entry : entries.value)
    {
      if (!entry)
      {
        return stop(unreadable("a journal entry row is missing"), "reading journal entries");
      }
      const StoredEntry& e     = *entry;
      const JournalEntryId eid = e.id().value();
      after                    = eid;
      ++r.entriesChecked;
      std::map<Unit, __int128> sums;
      for (const auto& p : e.postings())
      {
        const AccountId account = p.account_id().value();
        const auto it           = keys.find(account);
        if (it == keys.end())
        {
          add("I1", eid, "posting on unknown account " + std::to_string(account));
          continue;
        }
        sums.try_emplace(it->second.unit, 0).first->second += p.amount().value();
      }
      for (const auto& [unit, sum] : sums)
      {
        if (sum != 0)
        {
          add("I1", eid, "entry doesn't balance: " + toDecimal(sum));
        }
      }
      if (e.postings().size() != e.transfers().size() * 2)
      {
        add("I1b", eid, "postings != 2 x transfers");
      }
      std::map<TransferId, std::vector<const PostingRow*>> byTransfer;
      for (const auto& p : e.postings())
      {
        byTransfer.try_emplace(p.transfer_id().value()).first->second.push_back(&p);
      }
      for (const auto& t : e.transfers())
      {
        const TransferId tid   = t.id().value();
        const AccountId fromId = t.from_account_id().value();
        const AccountId toId   = t.to_account_id().value();
        const Amount amount    = t.amount().value();
        const auto* const ps   = boxpp::valueAt(byTransfer, tid);
        const bool ok          = ps && ps->size() == 2 && [&]
        {
          const auto* const first  = boxpp::elementAt(*ps, 0);
          const auto* const second = boxpp::elementAt(*ps, 1);
          if (!first || !second || !*first || !*second)
          {
            return false;
          }
          const bool firstIsDebit      = (*first)->amount().value() < 0;
          const PostingRow* const from = firstIsDebit ? *first : *second;
          const PostingRow* const to   = firstIsDebit ? *second : *first;
          return from->account_id().value() == fromId && to->account_id().value() == toId && amount > 0 && from->amount().value() == -amount &&
                 to->amount().value() == amount;
        }();
        if (!ok)
        {
          add("I1b", eid, "transfer " + std::to_string(tid) + " doesn't match its postings");
        }
        const auto f  = keys.find(fromId);
        const auto to = keys.find(toId);
        if (f != keys.end() && to != keys.end() && f->second.unit != to->second.unit)
        {
          add("I5", eid, "transfer " + std::to_string(tid) + " crosses units");
        }
      }
    }
  }

  // I9: global Σ of balances = 0 per unit.
  const auto sums = storage_.balanceSumsByUnit();
  if (!sums.ok())
  {
    return stop(*sums.failure, "summing balances");
  }
  for (const auto& s : sums.value)
  {
    if (!s)
    {
      return stop(unreadable("a balance sum row is missing"), "summing balances");
    }
    if (s->sum().value() != 0)
    {
      add("I9", 0, "unit " + unitOfSum(*s).toString() + " sums to " + std::to_string(s->sum().value()));
    }
  }

  // I11: linked balances (e.g. rake points issued == house_rake x 10^6), per unit.
  for (const auto& link : catalog_.balanceLinks())
  {
    const auto sources = storage_.balanceSumsOfType(link.source);
    const auto targets = storage_.balanceSumsOfType(link.target);
    if (!sources.ok() || !targets.ok())
    {
      return stop(sources.ok() ? *targets.failure : *sources.failure, "summing " + link.name);
    }
    std::map<Unit, __int128> expected; // target unit -> Σ source x ratio
    for (const auto& s : sources.value)
    {
      if (!s)
      {
        return stop(unreadable("a balance sum row is missing"), "summing " + link.name);
      }
      const Unit unit  = unitOfSum(*s);
      const Amount sum = s->sum().value();
      if (const auto target = link.targetUnit(unit))
      {
        expected.try_emplace(*target, 0).first->second += static_cast<__int128>(sum) * link.ratio;
      }
      else if (sum != 0)
      {
        add("I11", 0, link.name + ": unit " + unit.toString() + " has no linked unit");
      }
    }
    std::map<Unit, Amount> actual;
    for (const auto& s : targets.value)
    {
      if (!s)
      {
        return stop(unreadable("a balance sum row is missing"), "summing " + link.name);
      }
      actual.insert_or_assign(unitOfSum(*s), s->sum().value());
    }
    std::set<Unit> units;
    for (const auto& [u, _] : expected)
    {
      units.insert(u);
    }
    for (const auto& [u, _] : actual)
    {
      units.insert(u);
    }
    for (const auto& u : units)
    {
      const auto* const expectedSum = boxpp::valueAt(expected, u);
      const auto* const actualSum   = boxpp::valueAt(actual, u);
      const __int128 e              = expectedSum ? *expectedSum : 0;
      const __int128 t              = actualSum ? *actualSum : 0;
      if (e + t != 0)
      {
        add("I11", 0, link.name + ": unit " + u.toString() + " holds " + toDecimal(t) + ", expected " + toDecimal(-e));
      }
    }
  }
  return r;
}

} // namespace ledger
