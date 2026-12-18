#include "service/reconcile/Reconciler.hpp"

#include "AccountDataValidator.hpp"
#include "CheckpointDataValidator.hpp"
#include "MoneyConfigSumDataValidator.hpp"
#include "ReconcileReportValidator.hpp"
#include "ViolationValidator.hpp"
#include "generated/cpp/types/InvariantCode.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/TextForPeople.hpp"

#include <algorithm>
#include <set>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace ledger
{

namespace
{

// A sum wider than a Cents (Σ over a journal entry, a balance link's Σ x ratio) in decimal.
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
Violation getViolation(const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
{
  return expectValid(ViolationValidator::create({
                       .invariant = expectValid(ledger_api::InvariantCode::create(invariant), std::string("invariant code ") + invariant),
                       .subject   = subject,
                       .message   = asMessage(words),
                     }),
                     "a violation");
}

void addViolation(ReconcileReport::Fields& report, const char* invariant, const std::uint64_t subject, const std::string& words) noexcept
{
  report.violations.push_back(getViolation(invariant, subject, words));
}

// Why a run stopped: the storage failed while doing `where`.
std::string storageFailedWhile(const std::string& where, const boxpp::StorageError& failure) noexcept
{
  return "storage failed while " + where + ": " + failure.message();
}

// Whether a transfer's two postings are the ones it made: one taking `amount` from its from
// account, one adding it to its to account (in either order).
bool matchesItsPostings(const TransferData& transfer, const std::vector<const PostingData*>& postings) noexcept
{
  const PostingData* const* const first  = boxpp::elementAt(postings, 0);
  const PostingData* const* const second = boxpp::elementAt(postings, 1);
  if (postings.size() != 2 || !first || !second || !*first || !*second)
  {
    return false;
  }

  const Cents amount            = asCents(transfer.amount());
  const bool firstIsDebit       = (*first)->amount() < 0;
  const PostingData* const from = firstIsDebit ? *first : *second;
  const PostingData* const to   = firstIsDebit ? *second : *first;
  return from->account_id() == transfer.from_account_id() && to->account_id() == transfer.to_account_id() && asCents(from->amount()) == -amount &&
         asCents(to->amount()) == amount;
}

// One journal entry: I1 (Σ = 0 per money config), I1b (two matching postings per transfer), I5 (no
// transfer between money configs).
void checkJournalEntry(const JournalEntryData& getJournalEntry, const std::map<AccountId, MoneyConfig>& moneyConfigs, ReconcileReport::Fields& report) noexcept
{
  const std::uint64_t journalEntryId = journalEntry.id().value();
  std::map<MoneyConfig, __int128> sums;
  for (const PostingData& posting : journalEntry.postings())
  {
    const MoneyConfig* const moneyConfig = boxpp::valueAt(moneyConfigs, posting.account_id());
    if (!moneyConfig)
    {
      addViolation(report, "I1", journalEntryId, "posting on unknown account " + posting.account_id().toString());
      continue;
    }

    sums.try_emplace(*moneyConfig, 0).first->second += posting.amount().value();
  }

  for (const auto& [moneyConfig, sum] : sums)
  {
    if (sum != 0)
    {
      addViolation(report, "I1", journalEntryId, "journal entry doesn't balance: " + toDecimal(sum));
    }
  }

  if (journalEntry.postings().size() != journalEntry.transfers().size() * 2)
  {
    addViolation(report, "I1b", journalEntryId, "postings != 2 x transfers");
  }

  std::map<TransferId, std::vector<const PostingData*>> postingsByTransfer;
  for (const PostingData& posting : journalEntry.postings())
  {
    postingsByTransfer.try_emplace(posting.transfer_id()).first->second.push_back(&posting);
  }

  for (const TransferData& transfer : journalEntry.transfers())
  {
    const std::uint64_t transferId                                  = transfer.id().value();
    const std::vector<const PostingData*>* const postingsOfTransfer = boxpp::valueAt(postingsByTransfer, transfer.id());
    if (!postingsOfTransfer || !matchesItsPostings(transfer, *postingsOfTransfer))
    {
      addViolation(report, "I1b", journalEntryId, "transfer " + std::to_string(transferId) + " doesn't match its postings");
    }

    const MoneyConfig* const fromMoneyConfig = boxpp::valueAt(moneyConfigs, transfer.from_account_id());
    const MoneyConfig* const toMoneyConfig   = boxpp::valueAt(moneyConfigs, transfer.to_account_id());
    if (fromMoneyConfig && toMoneyConfig && *fromMoneyConfig != *toMoneyConfig)
    {
      addViolation(report, "I5", journalEntryId, "transfer " + std::to_string(transferId) + " crosses money configs");
    }
  }
}

} // namespace

Reconciler::Reconciler(const Catalog& catalog, StorageReader& storage, StorageReader& checkpoints) noexcept
  : catalog_(catalog)
  , storage_(storage)
  , checkpoints_(checkpoints)
{
}

ReconcileReport Reconciler::run(const ReconcileOptions& options) noexcept
{
  return run(Reconciliation(options));
}

ReconcileReport Reconciler::run(const Reconciliation& reconciliation) noexcept
{
  ReconcileReport::Fields report{};
  if (const std::optional<std::string> stopped = runChecks(reconciliation, report))
  {
    report.error = asMessage(*stopped);
  }

  return expectValid(ReconcileReportValidator::create(report), "a reconciliation report");
}

std::optional<std::string> Reconciler::runChecks(const Reconciliation& reconciliation, ReconcileReport::Fields& report) noexcept
{
  std::map<AccountId, MoneyConfig> moneyConfigs;
  if (const std::optional<std::string> stopped = checkAccounts(reconciliation, report, moneyConfigs))
  {
    return stopped;
  }

  if (const std::optional<std::string> stopped = checkJournalEntries(reconciliation, moneyConfigs, report))
  {
    return stopped;
  }

  if (const std::optional<std::string> stopped = checkBalanceSums(report))
  {
    return stopped;
  }

  for (const BalanceLink& link : catalog_.getBalanceLinks())
  {
    if (const std::optional<std::string> stopped = checkBalanceLink(link, report))
    {
      return stopped;
    }
  }

  return std::nullopt;
}

std::optional<std::string>
Reconciler::checkAccounts(const Reconciliation& reconciliation, ReconcileReport::Fields& report, std::map<AccountId, MoneyConfig>& moneyConfigs) noexcept
{
  for (std::optional<AccountId> after = std::nullopt;;)
  {
    const boxpp::StorageResult<std::vector<AccountData>> accountsAfter = storage_.getAccountsAfter(after, reconciliation.batch().value());
    const std::vector<AccountData>* const accounts                     = valueOf(accountsAfter);
    if (!accounts)
    {
      return storageFailedWhile("reading accounts", errorOf(accountsAfter));
    }

    if (accounts->empty())
    {
      return std::nullopt;
    }

    for (const AccountData& account : *accounts)
    {
      after = account.id();
      moneyConfigs.insert_or_assign(account.id(), AccountDataValidator::toMoneyConfig(account));
    }

    if (const std::optional<std::string> stopped = checkAccountBatch(reconciliation, *accounts, report))
    {
      return stopped;
    }
  }
}

std::optional<std::string>
Reconciler::checkAccountBatch(const Reconciliation& reconciliation, const std::vector<AccountData>& accounts, ReconcileReport::Fields& report) noexcept
{
  std::vector<AccountId> ids;
  for (const AccountData& account : accounts)
  {
    ids.push_back(account.id());
  }

  const boxpp::StorageResult<std::vector<CheckpointData>> readCheckpoints = storage_.getCheckpoints(ids);
  const std::vector<CheckpointData>* const checkpoints                    = valueOf(readCheckpoints);
  if (!checkpoints)
  {
    return storageFailedWhile("reading checkpoints", errorOf(readCheckpoints));
  }

  std::map<AccountId, CheckpointData> checkpointOf;
  for (const CheckpointData& checkpoint : *checkpoints)
  {
    checkpointOf.insert_or_assign(checkpoint.account_id(), checkpoint);
  }

  // Only an account that moved since its checkpoint has postings to read.
  std::vector<AccountId> moved;
  for (const AccountData& account : accounts)
  {
    const CheckpointData* const verified = boxpp::valueAt(checkpointOf, account.id());
    if (!verified || verified->verified_seq().value() != account.seq().value())
    {
      moved.push_back(account.id());
    }
  }

  const boxpp::StorageResult<std::vector<PostingData>> postingsSinceCheckpoints = storage_.getPostingsSinceCheckpoints(moved);
  const std::vector<PostingData>* const postings                                = valueOf(postingsSinceCheckpoints);
  if (!postings)
  {
    return storageFailedWhile("reading postings", errorOf(postingsSinceCheckpoints));
  }

  std::map<AccountId, std::vector<PostingData>> postingsOf;
  for (const PostingData& posting : *postings)
  {
    std::vector<PostingData>& accountPostings = postingsOf.try_emplace(posting.account_id()).first->second;
    accountPostings.push_back(posting);
  }

  const std::vector<PostingData> noPostings;
  std::vector<CheckpointData> verifiedNow;
  for (const AccountData& account : accounts)
  {
    const std::vector<PostingData>* const accountPostings = boxpp::valueAt(postingsOf, account.id());
    if (const std::optional<std::string> stopped = checkAccount(
          reconciliation, account, boxpp::valueAt(checkpointOf, account.id()), accountPostings ? *accountPostings : noPostings, report, verifiedNow))
    {
      return stopped;
    }
  }

  if (const boxpp::StorageResult<void> failure = checkpoints_.saveCheckpoints(verifiedNow); !failure.ok())
  {
    return storageFailedWhile("saving checkpoints", errorOf(failure));
  }

  return std::nullopt;
}

std::optional<std::string> Reconciler::checkAccount(const Reconciliation& reconciliation,
                                                    const AccountData& account,
                                                    const CheckpointData* const verified,
                                                    const std::vector<PostingData>& postings,
                                                    ReconcileReport::Fields& report,
                                                    std::vector<CheckpointData>& verifiedNow) noexcept
{
  const std::uint64_t id     = account.id().value();
  const std::uint64_t seqNow = account.seq().value();
  const Cents accountBalance = account.balance();
  ++report.accounts_checked;
  const std::uint64_t violationsBefore    = report.violations.size();
  const AccountTypeDef* const accountType = catalog_.getAccountType(account.type_id());
  if (const std::optional<std::string> shapeError = catalog_.checkAccountShape(AccountDataValidator::toAccount(account)))
  {
    addViolation(report, "I10", id, *shapeError);
  }

  const OwnerTypeDef* const ownerType = accountType ? catalog_.getOwnerType(accountType->owner_type_id()) : nullptr;
  if (accountType && getOwnerType && getOwnerType->has_owner_id() && reconciliation.ownerExists &&
      !reconciliation.ownerExists(accountType->owner_type_id(), account.owner_id()))
  {
    addViolation(report, "I10", id, "owner " + account.owner_id().toString() + " does not exist");
  }

  const std::uint64_t verifiedSeq = verified ? verified->verified_seq().value() : 0;
  std::uint64_t seq               = verifiedSeq;
  Cents balance                   = verified ? verified->verified_balance() : asCents(0);
  for (const PostingData& posting : postings)
  {
    const std::uint64_t postingSeq = posting.seq().value();
    const Cents balanceAfter       = posting.balance_after();
    ++report.postings_checked;
    if (postingSeq != seq + 1)
    {
      addViolation(report, "I3", id, "seq gap or duplicate: expected " + std::to_string(seq + 1) + ", found " + std::to_string(postingSeq));
    }

    seq                                       = postingSeq;
    const std::optional<Cents> chainedBalance = checked::add(balance, asCents(posting.amount()));
    if (!chainedBalance || balanceAfter != *chainedBalance)
    {
      addViolation(report, "I2", id, "balance_after chain broken at seq " + std::to_string(postingSeq));
      balance = balanceAfter;
    }
    else
    {
      balance = *chainedBalance;
    }

    if (accountType && !accountType->allow_negative() && balanceAfter < 0)
    {
      addViolation(report, "I4", id, "negative balance at seq " + std::to_string(postingSeq));
    }
  }

  if (seq != seqNow)
  {
    addViolation(report, "I3", id, "account seq " + std::to_string(seqNow) + " != last posting " + std::to_string(seq));
  }

  if (balance != accountBalance)
  {
    addViolation(report, "I2", id, "running balance " + accountBalance.toString() + " != sum of postings " + balance.toString());
  }

  if (accountType && !accountType->allow_negative() && accountBalance < 0)
  {
    addViolation(report, "I4", id, "negative running balance");
  }

  if (account.status_id() == AccountStatus::Closed && accountBalance != 0)
  {
    addViolation(report, "I7", id, "closed account holds " + accountBalance.toString());
  }

  const bool clean = report.violations.size() == violationsBefore;
  if (!reconciliation.save_checkpoints() || !clean || seqNow <= verifiedSeq)
  {
    return std::nullopt;
  }

  const Result<CheckpointData> saved = asResult(CheckpointDataValidator::create({
    .account_id       = account.id(),
    .verified_seq     = account.seq(),
    .verified_balance = account.balance(),
  }));

  if (!saved.value)
  {
    return storageFailedWhile("saving a checkpoint", storageError(boxpp::StorageErrorType::Corrupt, saved.error));
  }

  verifiedNow.push_back(*saved.value);
  return std::nullopt;
}

std::optional<std::string> Reconciler::checkJournalEntries(const Reconciliation& reconciliation,
                                                           const std::map<AccountId, MoneyConfig>& moneyConfigs,
                                                           ReconcileReport::Fields& report) noexcept
{
  // Journal entry ids start at 1, so a start of 0 is no id: from the first.
  for (std::optional<JournalEntryId> after = JournalEntryId::create(reconciliation.journal_entries_after()).value;;)
  {
    const boxpp::StorageResult<std::vector<JournalEntryData>> journalEntriesAfter = storage_.getJournalEntriesAfter(after, reconciliation.batch().value());
    const std::vector<JournalEntryData>* const journalEntries                     = valueOf(journalEntriesAfter);
    if (!journalEntries)
    {
      return storageFailedWhile("reading journal entries", errorOf(journalEntriesAfter));
    }

    if (journalEntries->empty())
    {
      return std::nullopt;
    }

    for (const JournalEntryData& getJournalEntry : *journalEntries)
    {
      after = journalEntry.id();
      ++report.journal_entries_checked;
      report.last_journal_entry_id = std::max(report.last_journal_entry_id, journalEntry.id().value());
      checkJournalEntry(journalEntry, moneyConfigs, report);
    }
  }
}

std::optional<std::string> Reconciler::checkBalanceSums(ReconcileReport::Fields& report) noexcept
{
  const boxpp::StorageResult<std::vector<MoneyConfigSumData>> balanceSumsByMoneyConfig = storage_.getBalanceSumsByMoneyConfig();
  const std::vector<MoneyConfigSumData>* const sums                                    = valueOf(balanceSumsByMoneyConfig);
  if (!sums)
  {
    return storageFailedWhile("summing balances", errorOf(balanceSumsByMoneyConfig));
  }

  for (const MoneyConfigSumData& moneyConfigSum : *sums)
  {
    if (moneyConfigSum.sum().value() != 0)
    {
      addViolation(
        report, "I9", 0, "money config " + MoneyConfigSumDataValidator::toMoneyConfig(moneyConfigSum).toJson() + " sums to " + moneyConfigSum.sum().toString());
    }
  }

  return std::nullopt;
}

std::optional<std::string> Reconciler::checkBalanceLink(const BalanceLink& link, ReconcileReport::Fields& report) noexcept
{
  const std::string linkName                                                    = link.name().value();
  const boxpp::StorageResult<std::vector<MoneyConfigSumData>> balanceSumsOfType = storage_.getBalanceSumsOfType(link.source_account_type_id());
  const boxpp::StorageResult<std::vector<MoneyConfigSumData>> readTargets       = storage_.getBalanceSumsOfType(link.target_account_type_id());
  const std::vector<MoneyConfigSumData>* const sources                          = valueOf(balanceSumsOfType);
  const std::vector<MoneyConfigSumData>* const targets                          = valueOf(readTargets);
  if (!sources)
  {
    return storageFailedWhile("summing " + linkName, errorOf(balanceSumsOfType));
  }

  if (!targets)
  {
    return storageFailedWhile("summing " + linkName, errorOf(readTargets));
  }

  std::map<MoneyConfig, __int128> expected; // target money config -> Σ source x ratio
  for (const MoneyConfigSumData& sourceSum : *sources)
  {
    const MoneyConfig moneyConfig = MoneyConfigSumDataValidator::toMoneyConfig(sourceSum);
    const Cents sum               = sourceSum.sum();
    if (const std::optional<MoneyConfig> target = link.targetMoneyConfig ? link.targetMoneyConfig(moneyConfig) : std::nullopt)
    {
      expected.try_emplace(*target, 0).first->second += static_cast<__int128>(sum.value()) * link.ratio().value();
    }
    else if (sum != 0)
    {
      addViolation(report, "I11", 0, linkName + ": money config " + moneyConfig.toJson() + " has no linked money config");
    }
  }

  std::map<MoneyConfig, Cents> actual;
  for (const MoneyConfigSumData& targetSum : *targets)
  {
    actual.insert_or_assign(MoneyConfigSumDataValidator::toMoneyConfig(targetSum), targetSum.sum());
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

  for (const MoneyConfig& moneyConfig : linkedMoneyConfigs)
  {
    const __int128* const expectedSum = boxpp::valueAt(expected, moneyConfig);
    const Cents* const actualSum      = boxpp::valueAt(actual, moneyConfig);
    const __int128 sourcesTimesRatio  = expectedSum ? *expectedSum : 0;
    const __int128 targetsSum         = actualSum ? actualSum->value() : 0;
    if (sourcesTimesRatio + targetsSum != 0)
    {
      addViolation(report,
                   "I11",
                   0,
                   linkName + ": money config " + moneyConfig.toJson() + " holds " + toDecimal(targetsSum) + ", expected " + toDecimal(-sourcesTimesRatio));
    }
  }

  return std::nullopt;
}

} // namespace ledger
