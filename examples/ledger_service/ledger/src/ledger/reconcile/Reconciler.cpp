#include "ledger/reconcile/Reconciler.hpp"

#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "ReconcileOptionsValidator.hpp"
#include "ReconcileReportValidator.hpp"
#include "ViolationValidator.hpp"
#include "generated/cpp/types/InvariantCode.hpp"
#include "generated/cpp/types/ReconcileBatch.hpp"
#include "ledger/core/CheckedArithmetic.hpp"

#include <map>
#include <set>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

ReconcileOptions defaultReconcileOptions() noexcept
{
  const auto batch = ledger_api::ReconcileBatch::create(1000);
  if (!batch.value)
  {
    boxpp::fatal("a reconciliation batch of 1000: " + batch.error.value_or("invalid"));
  }
  return certain(ReconcileOptionsValidator::create({
                   .save_checkpoints      = true,
                   .journal_entries_after = 0,
                   .batch                 = *batch.value,
                 }),
                 "the default reconciliation");
}

bool clean(const ReconcileReport& report) noexcept
{
  return report.violations().empty() && !report.error();
}

Reconciler::Reconciler(const Catalog& catalog, StorageReader& storage) noexcept : catalog_(catalog), storage_(storage)
{
}

ReconcileReport Reconciler::run() noexcept
{
  return run(Reconciliation(defaultReconcileOptions()));
}

ReconcileReport Reconciler::run(const ReconcileOptions& options) noexcept
{
  return run(Reconciliation(options));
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

// A finding: the invariant (one of the README's codes, written here), what it is about and why.
Violation violation(const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
{
  const auto code = ledger_api::InvariantCode::create(invariant);
  if (!code.value)
  {
    boxpp::fatal(std::string("invariant code ") + invariant + ": " + code.error.value_or("invalid"));
  }
  return certain(ViolationValidator::create({
                   .invariant = *code.value,
                   .subject   = subject,
                   .message   = message(words),
                 }),
                 "a violation");
}
} // namespace

ReconcileReport Reconciler::run(const Reconciliation& opt) noexcept
{
  ReconcileReport::Fields r{};
  const auto add = [&r](const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
  {
    r.violations.push_back(violation(invariant, subject, words));
  };
  const auto finish = [&r]() noexcept
  {
    return certain(ReconcileReportValidator::create(r), "a reconciliation report");
  };
  // A storage failure ends the run: the report says where.
  const auto stop = [&r, &finish](const StorageFailure& f, const std::string& where) noexcept
  {
    r.error = message("storage failed while " + where + ": " + f.message().value());
    return finish();
  };
  const std::uint64_t batch = opt.batch().value();

  // Per account: I2 (balance = chain), I3 (seq contiguous), I4 (no forbidden negative), I10 (shape),
  // closed accounts hold 0 (I7, generic form).
  std::map<AccountId, MoneyConfig> moneyConfigs;
  for (std::optional<AccountId> after = std::nullopt;;)
  {
    const auto read            = storage_.accountsAfter(after, batch);
    const auto* const accounts = valueOf(read);
    if (!accounts)
    {
      return stop(failureOf(read), "reading accounts");
    }
    if (accounts->empty())
    {
      break;
    }
    for (const auto& row : *accounts)
    {
      const std::uint64_t id      = row.id().value();
      const std::uint64_t seqNow  = row.seq().value();
      const Amount accountBalance = row.balance().value();
      after                       = row.id();
      moneyConfigs.insert_or_assign(row.id(), AccountDataValidator::toMoneyConfig(row));
      ++r.accounts_checked;
      const std::uint64_t before = r.violations.size();
      const auto* const type     = catalog_.accountType(row.type_id());
      if (const auto e = catalog_.checkAccountShape(AccountDataValidator::toAccount(row)))
      {
        add("I10", id, *e);
      }
      const auto* const ownerType = type ? catalog_.ownerType(type->owner_type_id()) : nullptr;
      if (type && ownerType && ownerType->has_owner_id() && opt.ownerExists && !opt.ownerExists(type->owner_type_id(), row.owner_id()))
      {
        add("I10", id, "owner " + std::to_string(row.owner_id().value()) + " does not exist");
      }

      const auto readCheckpoint    = storage_.checkpoint(row.id());
      const auto* const checkpoint = valueOf(readCheckpoint);
      if (!checkpoint)
      {
        return stop(failureOf(readCheckpoint), "reading a checkpoint");
      }
      const CheckpointData* const verified = *checkpoint ? &**checkpoint : nullptr;
      const std::uint64_t verifiedSeq      = verified ? verified->verified_seq().value() : 0;
      const auto readPostings              = storage_.postingsOf(row.id(), verified ? std::optional<Seq>(verified->verified_seq()) : std::nullopt);
      const auto* const postings           = valueOf(readPostings);
      if (!postings)
      {
        return stop(failureOf(readPostings), "reading postings");
      }
      std::uint64_t seq = verifiedSeq;
      Amount balance    = verified ? verified->verified_balance().value() : 0;
      for (const auto& p : *postings)
      {
        const std::uint64_t postingSeq = p.seq().value();
        const Amount balanceAfter      = p.balance_after().value();
        ++r.postings_checked;
        if (postingSeq != seq + 1)
        {
          add("I3", id, "seq gap or duplicate: expected " + std::to_string(seq + 1) + ", found " + std::to_string(postingSeq));
        }
        seq             = postingSeq;
        const auto next = checked::add(balance, p.amount().value());
        if (!next || balanceAfter != *next)
        {
          add("I2", id, "balance_after chain broken at seq " + std::to_string(postingSeq));
          balance = balanceAfter;
        }
        else
        {
          balance = *next;
        }
        if (type && !type->allow_negative() && balanceAfter < 0)
        {
          add("I4", id, "negative balance at seq " + std::to_string(postingSeq));
        }
      }
      if (seq != seqNow)
      {
        add("I3", id, "account seq " + std::to_string(seqNow) + " != last posting " + std::to_string(seq));
      }
      if (balance != accountBalance)
      {
        add("I2", id, "running balance " + std::to_string(accountBalance) + " != sum of postings " + std::to_string(balance));
      }
      if (type && !type->allow_negative() && accountBalance < 0)
      {
        add("I4", id, "negative running balance");
      }
      if (row.status_id() == AccountStatus::Closed && accountBalance != 0)
      {
        add("I7", id, "closed account holds " + std::to_string(accountBalance));
      }

      if (opt.save_checkpoints() && r.violations.size() == before && seqNow > verifiedSeq)
      {
        const auto saved = made(CheckpointDataValidator::create({
          .account_id       = row.id(),
          .verified_seq     = row.seq(),
          .verified_balance = row.balance(),
        }));
        if (!saved.value)
        {
          return stop(storageFailure(StorageFault::Corrupt, saved.error), "saving a checkpoint");
        }
        if (const auto f = storage_.saveCheckpoint(*saved.value))
        {
          return stop(*f, "saving a checkpoint");
        }
      }
    }
  }

  // Per journal entry: I1 (Σ = 0 per money config), I1b (two matching postings per transfer), I5 (no
  // transfer between money configs). Journal entry ids start at 1, so a start of 0 is no id: from the first.
  for (std::optional<JournalEntryId> after = JournalEntryId::create(opt.journal_entries_after()).value;;)
  {
    const auto read                  = storage_.journalEntriesAfter(after, batch);
    const auto* const journalEntries = valueOf(read);
    if (!journalEntries)
    {
      return stop(failureOf(read), "reading journal entries");
    }
    if (journalEntries->empty())
    {
      break;
    }
    for (const auto& e : *journalEntries)
    {
      const std::uint64_t eid = e.id().value();
      after                   = e.id();
      ++r.journal_entries_checked;
      std::map<MoneyConfig, __int128> sums;
      for (const auto& p : e.postings())
      {
        const auto* const moneyConfig = boxpp::valueAt(moneyConfigs, p.account_id());
        if (!moneyConfig)
        {
          add("I1", eid, "posting on unknown account " + std::to_string(p.account_id().value()));
          continue;
        }
        sums.try_emplace(*moneyConfig, 0).first->second += p.amount().value();
      }
      for (const auto& [moneyConfig, sum] : sums)
      {
        if (sum != 0)
        {
          add("I1", eid, "journal entry doesn't balance: " + toDecimal(sum));
        }
      }
      if (e.postings().size() != e.transfers().size() * 2)
      {
        add("I1b", eid, "postings != 2 x transfers");
      }
      std::map<TransferId, std::vector<const PostingData*>> byTransfer;
      for (const auto& p : e.postings())
      {
        byTransfer.try_emplace(p.transfer_id()).first->second.push_back(&p);
      }
      for (const auto& t : e.transfers())
      {
        const std::uint64_t tid = t.id().value();
        const Amount amount     = t.amount().value();
        const auto* const ps    = boxpp::valueAt(byTransfer, t.id());
        const bool matches      = ps && ps->size() == 2 && [&]() noexcept
        {
          const auto* const first  = boxpp::elementAt(*ps, 0);
          const auto* const second = boxpp::elementAt(*ps, 1);
          if (!first || !second || !*first || !*second)
          {
            return false;
          }
          const bool firstIsDebit       = (*first)->amount().value() < 0;
          const PostingData* const from = firstIsDebit ? *first : *second;
          const PostingData* const to   = firstIsDebit ? *second : *first;
          return from->account_id() == t.from_account_id() && to->account_id() == t.to_account_id() && from->amount().value() == -amount &&
                 to->amount().value() == amount;
        }();
        if (!matches)
        {
          add("I1b", eid, "transfer " + std::to_string(tid) + " doesn't match its postings");
        }
        const auto* const fromMoneyConfig = boxpp::valueAt(moneyConfigs, t.from_account_id());
        const auto* const toMoneyConfig   = boxpp::valueAt(moneyConfigs, t.to_account_id());
        if (fromMoneyConfig && toMoneyConfig && *fromMoneyConfig != *toMoneyConfig)
        {
          add("I5", eid, "transfer " + std::to_string(tid) + " crosses money configs");
        }
      }
    }
  }

  // I9: global Σ of balances = 0 per money config.
  const auto readSums    = storage_.balanceSumsByMoneyConfig();
  const auto* const sums = valueOf(readSums);
  if (!sums)
  {
    return stop(failureOf(readSums), "summing balances");
  }
  for (const auto& s : *sums)
  {
    if (s.sum().value() != 0)
    {
      add("I9", 0, "money config " + toText(MoneyConfigSumDataValidator::toMoneyConfig(s)) + " sums to " + std::to_string(s.sum().value()));
    }
  }

  // I11: linked balances (e.g. rake points issued == house_rake x 10^6), per money config.
  for (const auto& link : catalog_.balanceLinks())
  {
    const std::string linkName = link.name().value();
    const auto readSources     = storage_.balanceSumsOfType(link.source_type_id());
    const auto readTargets     = storage_.balanceSumsOfType(link.target_type_id());
    const auto* const sources  = valueOf(readSources);
    const auto* const targets  = valueOf(readTargets);
    if (!sources)
    {
      return stop(failureOf(readSources), "summing " + linkName);
    }
    if (!targets)
    {
      return stop(failureOf(readTargets), "summing " + linkName);
    }
    std::map<MoneyConfig, __int128> expected; // target money config -> Σ source x ratio
    for (const auto& s : *sources)
    {
      const MoneyConfig moneyConfig = MoneyConfigSumDataValidator::toMoneyConfig(s);
      const Amount sum              = s.sum().value();
      if (const auto target = link.targetMoneyConfig ? link.targetMoneyConfig(moneyConfig) : std::nullopt)
      {
        expected.try_emplace(*target, 0).first->second += static_cast<__int128>(sum) * link.ratio().value();
      }
      else if (sum != 0)
      {
        add("I11", 0, linkName + ": money config " + toText(moneyConfig) + " has no linked money config");
      }
    }
    std::map<MoneyConfig, Amount> actual;
    for (const auto& s : *targets)
    {
      actual.insert_or_assign(MoneyConfigSumDataValidator::toMoneyConfig(s), s.sum().value());
    }
    std::set<MoneyConfig> linkedMoneyConfigs;
    for (const auto& [moneyConfig, sum] : expected)
    {
      linkedMoneyConfigs.insert(moneyConfig);
    }
    for (const auto& [moneyConfig, sum] : actual)
    {
      linkedMoneyConfigs.insert(moneyConfig);
    }
    for (const auto& moneyConfig : linkedMoneyConfigs)
    {
      const auto* const expectedSum = boxpp::valueAt(expected, moneyConfig);
      const auto* const actualSum   = boxpp::valueAt(actual, moneyConfig);
      const __int128 e              = expectedSum ? *expectedSum : 0;
      const __int128 t              = actualSum ? *actualSum : 0;
      if (e + t != 0)
      {
        add("I11", 0, linkName + ": money config " + toText(moneyConfig) + " holds " + toDecimal(t) + ", expected " + toDecimal(-e));
      }
    }
  }
  return finish();
}

} // namespace ledger
