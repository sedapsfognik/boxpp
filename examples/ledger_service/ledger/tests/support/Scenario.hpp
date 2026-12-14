#pragma once

// A random but reproducible stream of business operations through the templates. Used by the
// property tests (invariants hold after any sequence) and by the differential test (PostgreSQL storage
// produces exactly the same balances as the in-memory oracle). Every operation is a request model,
// as a client sends it, through its template; the hand settlement, which has no endpoint, is built
// from its model.

#include "Account.hpp"
#include "MoneyConfig.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/JournalEntrySpec.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"
#include "ledger/engine/Ledger.hpp"
#include "support/ScenarioStats.hpp"

#include <cstdint>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ledger::test
{

class Scenario
{
public:
  Scenario(Ledger& ledger, std::uint32_t seed, std::uint32_t players = 8) noexcept;
  ScenarioStats run(std::uint64_t steps) noexcept;

private:
  // A random element, or nullptr when there is none (no draw then).
  template<class Container>
  const typename Container::value_type* pickRandom(const Container& container) noexcept;
  std::uint64_t randomPlayer() noexcept;
  // 1 to `max`.
  Amount randomAmount(std::uint64_t max) noexcept;
  MoneyConfig randomMoneyConfig() noexcept;
  // `prefix` and the step's number: an id unique to the step ("bonus12").
  static std::string stepId(const char* prefix, std::uint64_t stepNumber) noexcept;
  // Posts a template's journal entry; a posted one may be reversed or replayed by a later step.
  PostingResult post(const Result<JournalEntrySpec>& spec) noexcept;

  // A JSON object of these fields (without the braces), and its fields.
  static std::string jsonObject(const std::string& fields) noexcept;
  static std::string jsonText(const char* name, const std::string& value) noexcept;
  static std::string jsonNumber(const char* name, std::uint64_t value) noexcept;
  static std::string jsonFunds(const char* name, const MoneyConfig& moneyConfig, Amount amount) noexcept;

  // A payment's fields (Payment): what a withdrawal's every step names, whatever its request.
  static std::string paymentFields(
    std::uint64_t player, const MoneyConfig& moneyConfig, Amount amount, ledger_api::PaymentProvider provider, const std::string& transactionId) noexcept;

  // The fields every player operation starts with (PlayerOperationWithReason).
  static std::string operationFields(std::uint64_t player, const std::string& key, UpdateBalanceReason reason) noexcept;

  // A casino round's fields (CasinoRound).
  std::string casinoRoundFields(std::uint64_t player, const std::string& roundId, const std::string& txId, UpdateBalanceReason reason) const noexcept;

  // One random operation: step() draws which, the others are the operations it draws from.
  PostingResult step(std::uint64_t stepNumber) noexcept;
  PostingResult approveDeposit(std::uint64_t stepNumber) noexcept;
  PostingResult requestWithdrawal(std::uint64_t stepNumber) noexcept;
  // Pays, returns or withholds a withdrawal requested before.
  PostingResult finishWithdrawal() noexcept;
  PostingResult chargeBackDeposit(std::uint64_t stepNumber) noexcept;
  PostingResult transferP2p(std::uint64_t stepNumber) noexcept;
  PostingResult creditPromo(std::uint64_t stepNumber) noexcept;
  PostingResult buyIntoPoker(std::uint64_t stepNumber) noexcept;
  // A hand between two players seated at the same table.
  PostingResult playHandAtATable(std::uint64_t stepNumber) noexcept;
  // A hand between seated players `playerA` and `playerB` at `table`: one pot, `playerB` wins it.
  PostingResult playHand(const std::string& table, const std::string& handId, std::uint64_t playerA, std::uint64_t playerB) noexcept;
  PostingResult cashOutOfPoker(std::uint64_t stepNumber) noexcept;
  // Reserves a deposit and activates a casino bonus on it.
  PostingResult activateBonus(std::uint64_t stepNumber) noexcept;
  PostingResult placeBet(std::uint64_t stepNumber) noexcept;
  PostingResult payWin(std::uint64_t stepNumber) noexcept;
  // Reverses a journal entry posted before.
  PostingResult reversePosted() noexcept;
  // Posts a journal entry posted before again: AlreadyPosted.
  PostingResult replayPosted() noexcept;

  // The live bonus of a player, if the scenario activated one.
  std::optional<std::string> bonusOf(std::uint64_t player) const noexcept;

  Ledger& ledger_;
  std::mt19937 random_;
  std::uint32_t players_;
  std::vector<JournalEntryId> postedEntries_;
  std::vector<JournalEntrySpec> postedSpecs_;                  // some of the posted journal entries, to replay
  std::vector<std::string> pendingWithdrawals_;                // each requested withdrawal's payment fields (Payment), whatever request takes them
  std::set<std::pair<std::uint64_t, std::string>> tables_;     // (player, table) for every seated player
  std::vector<std::pair<std::uint64_t, std::string>> bonuses_; // (player, bonus id) for every bonus activated
};

} // namespace ledger::test
