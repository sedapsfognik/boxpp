#include "ledger/reconcile/reconciler.h"

#include <map>
#include <set>

namespace ledger
{

bool ReconcileReport::clean() const
{
  return violations.empty();
}

Reconciler::Reconciler(const Catalog& catalog, StorageReader& storage) : catalog_(catalog), storage_(storage)
{
}

ReconcileReport Reconciler::run(const ReconcileOptions& opt)
{
  ReconcileReport r;
  auto add = [&](const char* inv, std::uint64_t subject, std::string msg)
  {
    r.violations.push_back(Violation{ inv, subject, std::move(msg) });
  };

  // Per account: I2 (balance = chain), I3 (seq contiguous), I4 (no forbidden negative), I10 (shape),
  // closed accounts hold 0 (I7, generic form).
  std::map<AccountId, AccountKey> keys;
  for (AccountId after = 0;;)
  {
    auto accounts = storage_.accountsAfter(after, opt.batch);
    if (accounts.empty())
      break;
    for (const auto& a : accounts)
    {
      after = a.id;
      keys.emplace(a.id, a.key);
      ++r.accountsChecked;
      const std::size_t before = r.violations.size();
      const auto* type         = catalog_.accountType(a.key.type);
      if (auto e = catalog_.checkKeyShape(a.key))
        add("I10", a.id, *e);
      if (type && opt.ownerExists && catalog_.ownerKind(type->ownerKind)->hasOwnerId && !opt.ownerExists(type->ownerKind, a.key.owner))
      {
        add("I10", a.id, "owner " + std::to_string(a.key.owner) + " does not exist");
      }

      auto cp        = storage_.checkpoint(a.id).value_or(StorageReader::Checkpoint{});
      Seq seq        = cp.seq;
      Amount balance = cp.balance;
      for (const auto& p : storage_.postingsOf(a.id, cp.seq))
      {
        ++r.postingsChecked;
        if (p.seq != seq + 1)
          add("I3", a.id, "seq gap or duplicate: expected " + std::to_string(seq + 1) + ", found " + std::to_string(p.seq));
        seq = p.seq;
        balance += p.amount;
        if (p.balanceAfter != balance)
        {
          add("I2", a.id, "balance_after chain broken at seq " + std::to_string(p.seq));
          balance = p.balanceAfter;
        }
        if (type && !type->allowNegative && p.balanceAfter < 0)
        {
          add("I4", a.id, "negative balance at seq " + std::to_string(p.seq));
        }
      }
      if (seq != a.seq)
        add("I3", a.id, "account seq " + std::to_string(a.seq) + " != last posting " + std::to_string(seq));
      if (balance != a.balance)
      {
        add("I2", a.id, "running balance " + std::to_string(a.balance) + " != sum of postings " + std::to_string(balance));
      }
      if (type && !type->allowNegative && a.balance < 0)
        add("I4", a.id, "negative running balance");
      if (!a.open && a.balance != 0)
        add("I7", a.id, "closed account holds " + std::to_string(a.balance));

      if (opt.saveCheckpoints && r.violations.size() == before && a.seq > cp.seq)
      {
        storage_.saveCheckpoint(a.id, StorageReader::Checkpoint{ a.seq, a.balance });
      }
    }
  }

  // Per entry: I1 (Σ = 0 per unit), I1b (two matching postings per transfer), I5 (no unit crossing).
  for (JournalEntryId after = opt.entriesAfter;;)
  {
    auto entries = storage_.entriesAfter(after, opt.batch);
    if (entries.empty())
      break;
    for (const auto& e : entries)
    {
      after = e.id;
      ++r.entriesChecked;
      std::map<Unit, Amount> sums;
      for (const auto& p : e.postings)
      {
        auto it = keys.find(p.accountId);
        if (it == keys.end())
        {
          add("I1", e.id, "posting on unknown account " + std::to_string(p.accountId));
          continue;
        }
        sums[it->second.unit] += p.amount;
      }
      for (const auto& [unit, sum] : sums)
      {
        if (sum != 0)
          add("I1", e.id, "entry doesn't balance: " + std::to_string(sum));
      }
      if (e.postings.size() != e.transfers.size() * 2)
        add("I1b", e.id, "postings != 2 x transfers");
      std::map<TransferId, std::vector<const PostingRecord*>> byTransfer;
      for (const auto& p : e.postings)
        byTransfer[p.transferId].push_back(&p);
      for (const auto& t : e.transfers)
      {
        const auto& ps = byTransfer[t.id];
        bool ok        = ps.size() == 2;
        if (ok)
        {
          const auto* from = ps[0]->amount < 0 ? ps[0] : ps[1];
          const auto* to   = ps[0]->amount < 0 ? ps[1] : ps[0];
          ok               = from->accountId == t.fromId && to->accountId == t.toId && from->amount == -t.amount && to->amount == t.amount;
        }
        if (!ok)
          add("I1b", e.id, "transfer " + std::to_string(t.id) + " doesn't match its postings");
        auto f = keys.find(t.fromId), to = keys.find(t.toId);
        if (f != keys.end() && to != keys.end() && f->second.unit != to->second.unit)
        {
          add("I5", e.id, "transfer " + std::to_string(t.id) + " crosses units");
        }
      }
    }
  }

  // I9: global Σ of balances = 0 per unit.
  for (const auto& s : storage_.balanceSumsByUnit())
  {
    if (s.sum != 0)
    {
      add("I9", 0, "unit " + s.unit.toString() + " sums to " + std::to_string(s.sum));
    }
  }

  // I11: linked balances (e.g. rake points issued == house_rake x 10^6), per unit.
  for (const auto& link : catalog_.balanceLinks())
  {
    std::map<Unit, __int128> expected; // target unit -> Σ source x ratio
    for (const auto& s : storage_.balanceSumsOfType(link.source))
      expected[Unit{ static_cast<MoneyType>(link.targetBase + s.unit.moneyType), s.unit.currency }] += static_cast<__int128>(s.sum) * link.ratio;
    std::map<Unit, Amount> actual;
    for (const auto& s : storage_.balanceSumsOfType(link.target))
      actual[s.unit] = s.sum;
    std::set<Unit> units;
    for (const auto& [u, _] : expected)
      units.insert(u);
    for (const auto& [u, _] : actual)
      units.insert(u);
    for (const auto& u : units)
    {
      const __int128 e = expected.count(u) ? expected[u] : 0;
      const __int128 t = actual.count(u) ? actual[u] : 0;
      if (e + t != 0)
        add("I11", 0, link.name + ": unit " + u.toString() + " holds " + std::to_string(static_cast<long long>(t)) + ", expected " +
                        std::to_string(static_cast<long long>(-e)));
    }
  }
  return r;
}

} // namespace ledger
