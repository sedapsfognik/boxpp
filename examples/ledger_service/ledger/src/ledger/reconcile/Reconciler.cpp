#include "ledger/reconcile/Reconciler.hpp"

#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "ReconcileReportValidator.hpp"
#include "ViolationValidator.hpp"
#include "generated/cpp/types/InvariantCode.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/core/StorageFailures.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/core/TextForPeople.hpp"
#include "ledger/reconcile/DefaultReconcileOptions.hpp"

#include <map>
#include <set>

#include <boxpp/CheckedAccess.hpp>

namespace ledger
{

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
// A sum wider than an Amount (Σ over a journal entry, a balance link's Σ x ratio) in decimal.
std::string toDecimal(const __int128 number) noexcept
{
  if (number == 0)
  {
    return "0";
  }
  const bool negative = number < 0;
  std::string digits;
  for (__int128 rest = negative ? -number : number; rest > 0; rest /= 10)
  {
    digits.insert(digits.begin(), static_cast<char>('0' + static_cast<std::int32_t>(rest % 10)));
  }
  return negative ? "-" + digits : digits;
}

// A finding: the invariant (one of the README's codes, written here), what it is about and why.
Violation violation(const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
{
  return expectValid(ViolationValidator::create({
                       .invariant = expectValid(ledger_api::InvariantCode::create(invariant), std::string("invariant code ") + invariant),
                       .subject   = subject,
                       .message   = asMessage(words),
                     }),
                     "a violation");
}

// Whether a transfer's two postings are the ones it made: one taking `amount` from its from
// account, one adding it to its to account (in either order).
bool matchesItsPostings(const TransferData& transfer, const std::vector<const PostingData*>& postings) noexcept
{
  const auto* const first  = boxpp::elementAt(postings, 0);
  const auto* const second = boxpp::elementAt(postings, 1);
  if (postings.size() != 2 || !first || !second || !*first || !*second)
  {
    return false;
  }
  const Amount amount           = transfer.amount().value();
  const bool firstIsDebit       = (*first)->amount().value() < 0;
  const PostingData* const from = firstIsDebit ? *first : *second;
  const PostingData* const to   = firstIsDebit ? *second : *first;
  return from->account_id() == transfer.from_account_id() && to->account_id() == transfer.to_account_id() && from->amount().value() == -amount &&
         to->amount().value() == amount;
}

} // namespace

ReconcileReport Reconciler::run(const Reconciliation& reconciliation) noexcept
{
  ReconcileReport::Fields report{};
  const auto add = [&report](const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
  {
    report.violations.push_back(violation(invariant, subject, words));
  };
  const auto finish = [&report]() noexcept
  {
    return expectValid(ReconcileReportValidator::create(report), "a reconciliation report");
  };
  // A storage failure ends the run: the report says where.
  const auto stop = [&report, &finish](const StorageFailure& failure, const std::string& where) noexcept
  {
    report.error = asMessage("storage failed while " + where + ": " + failure.message().value());
    return finish();
  };
  const std::uint64_t batch = reconciliation.batch().value();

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
      ++report.accounts_checked;
      const std::uint64_t before = report.violations.size();
      const auto* const type     = catalog_.accountType(row.type_id());
      if (const auto shapeError = catalog_.checkAccountShape(AccountDataValidator::toAccount(row)))
      {
        add("I10", id, *shapeError);
      }
      const auto* const ownerType = type ? catalog_.ownerType(type->owner_type_id()) : nullptr;
      if (type && ownerType && ownerType->has_owner_id() && reconciliation.ownerExists && !reconciliation.ownerExists(type->owner_type_id(), row.owner_id()))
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
      for (const auto& posting : *postings)
      {
        const std::uint64_t postingSeq = posting.seq().value();
        const Amount balanceAfter      = posting.balance_after().value();
        ++report.postings_checked;
        if (postingSeq != seq + 1)
        {
          add("I3", id, "seq gap or duplicate: expected " + std::to_string(seq + 1) + ", found " + std::to_string(postingSeq));
        }
        seq             = postingSeq;
        const auto next = checked::add(balance, posting.amount().value());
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

      if (reconciliation.save_checkpoints() && report.violations.size() == before && seqNow > verifiedSeq)
      {
        const auto saved = asResult(CheckpointDataValidator::create({
          .account_id       = row.id(),
          .verified_seq     = row.seq(),
          .verified_balance = row.balance(),
        }));
        if (!saved.value)
        {
          return stop(storageFailure(StorageFault::Corrupt, saved.error), "saving a checkpoint");
        }
        if (const auto failure = storage_.saveCheckpoint(*saved.value))
        {
          return stop(*failure, "saving a checkpoint");
        }
      }
    }
  }

  // Per journal entry: I1 (Σ = 0 per money config), I1b (two matching postings per transfer), I5 (no
  // transfer between money configs). Journal entry ids start at 1, so a start of 0 is no id: from the first.
  for (std::optional<JournalEntryId> after = JournalEntryId::create(reconciliation.journal_entries_after()).value;;)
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
    for (const auto& journalEntry : *journalEntries)
    {
      const std::uint64_t journalEntryId = journalEntry.id().value();
      after                              = journalEntry.id();
      ++report.journal_entries_checked;
      std::map<MoneyConfig, __int128> sums;
      for (const auto& posting : journalEntry.postings())
      {
        const auto* const moneyConfig = boxpp::valueAt(moneyConfigs, posting.account_id());
        if (!moneyConfig)
        {
          add("I1", journalEntryId, "posting on unknown account " + std::to_string(posting.account_id().value()));
          continue;
        }
        sums.try_emplace(*moneyConfig, 0).first->second += posting.amount().value();
      }
      for (const auto& [moneyConfig, sum] : sums)
      {
        if (sum != 0)
        {
          add("I1", journalEntryId, "journal entry doesn't balance: " + toDecimal(sum));
        }
      }
      if (journalEntry.postings().size() != journalEntry.transfers().size() * 2)
      {
        add("I1b", journalEntryId, "postings != 2 x transfers");
      }
      std::map<TransferId, std::vector<const PostingData*>> byTransfer;
      for (const auto& posting : journalEntry.postings())
      {
        byTransfer.try_emplace(posting.transfer_id()).first->second.push_back(&posting);
      }
      for (const auto& transfer : journalEntry.transfers())
      {
        const std::uint64_t transferId       = transfer.id().value();
        const auto* const postingsOfTransfer = boxpp::valueAt(byTransfer, transfer.id());
        if (!postingsOfTransfer || !matchesItsPostings(transfer, *postingsOfTransfer))
        {
          add("I1b", journalEntryId, "transfer " + std::to_string(transferId) + " doesn't match its postings");
        }
        const auto* const fromMoneyConfig = boxpp::valueAt(moneyConfigs, transfer.from_account_id());
        const auto* const toMoneyConfig   = boxpp::valueAt(moneyConfigs, transfer.to_account_id());
        if (fromMoneyConfig && toMoneyConfig && *fromMoneyConfig != *toMoneyConfig)
        {
          add("I5", journalEntryId, "transfer " + std::to_string(transferId) + " crosses money configs");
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
  for (const auto& moneyConfigSum : *sums)
  {
    if (moneyConfigSum.sum().value() != 0)
    {
      add("I9",
          0,
          "money config " + stableText(MoneyConfigSumDataValidator::toMoneyConfig(moneyConfigSum)) + " sums to " +
            std::to_string(moneyConfigSum.sum().value()));
    }
  }

  // I11: linked balances (journalEntry.g. rake points issued == house_rake x 10^6), per money config.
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
    for (const auto& sourceSum : *sources)
    {
      const MoneyConfig moneyConfig = MoneyConfigSumDataValidator::toMoneyConfig(sourceSum);
      const Amount sum              = sourceSum.sum().value();
      if (const auto target = link.targetMoneyConfig ? link.targetMoneyConfig(moneyConfig) : std::nullopt)
      {
        expected.try_emplace(*target, 0).first->second += static_cast<__int128>(sum) * link.ratio().value();
      }
      else if (sum != 0)
      {
        add("I11", 0, linkName + ": money config " + stableText(moneyConfig) + " has no linked money config");
      }
    }
    std::map<MoneyConfig, Amount> actual;
    for (const auto& targetSum : *targets)
    {
      actual.insert_or_assign(MoneyConfigSumDataValidator::toMoneyConfig(targetSum), targetSum.sum().value());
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
      const auto* const expectedSum    = boxpp::valueAt(expected, moneyConfig);
      const auto* const actualSum      = boxpp::valueAt(actual, moneyConfig);
      const __int128 sourcesTimesRatio = expectedSum ? *expectedSum : 0;
      const __int128 targets           = actualSum ? *actualSum : 0;
      if (sourcesTimesRatio + targets != 0)
      {
        add("I11", 0, linkName + ": money config " + stableText(moneyConfig) + " holds " + toDecimal(targets) + ", expected " + toDecimal(-sourcesTimesRatio));
      }
    }
  }
  return finish();
}

} // namespace ledger
