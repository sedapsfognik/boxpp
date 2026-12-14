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
  const typename Container::value_type* pick(const Container& container) noexcept;
  std::uint64_t player() noexcept;
  Amount amount(std::uint64_t max) noexcept;
  MoneyConfig randomMoneyConfig() noexcept;
  // `prefix` and `counter`: an id unique to the step ("bonus12").
  static std::string id(const char* prefix, std::uint64_t counter) noexcept;
  PostingResult post(const Result<JournalEntrySpec>& spec) noexcept;

  // A JSON object of these fields (without the braces).
  static std::string object(const std::string& fields) noexcept;
  static std::string text(const char* name, const std::string& value) noexcept;
  static std::string number(const char* name, std::uint64_t value) noexcept;
  static std::string fundsField(const char* name, const MoneyConfig& moneyConfig, Amount amount) noexcept;

  // A payment's fields (Payment): what a withdrawal's every step names, whatever its request.
  static std::string
  payment(std::uint64_t player, const MoneyConfig& moneyConfig, Amount amount, ledger_api::PaymentProvider provider, const std::string& transactionId) noexcept;

  // The fields every player operation starts with (PlayerOperationWithReason).
  static std::string operation(std::uint64_t player, const std::string& key, UpdateBalanceReason reason) noexcept;

  // A casino round's fields (CasinoRound).
  std::string casinoRound(std::uint64_t player, const std::string& roundId, const std::string& txId, UpdateBalanceReason reason) const noexcept;

  // A hand between seated players `playerA` and `playerB` at `table`: one pot, `playerB` wins it.
  PostingResult hand(const std::string& table, const std::string& handId, std::uint64_t playerA, std::uint64_t playerB) noexcept;
  PostingResult step(std::uint64_t stepNumber) noexcept;

  // The live bonus of a player, if the scenario activated one.
  std::optional<std::string> bonusOf(std::uint64_t player) const noexcept;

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
