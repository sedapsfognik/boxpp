#pragma once

// Rows → models: boxpp's row reader. One result row reads into its model by column name: the
// columns have the model's field names, a column the model doesn't have (created_at, a posting's own
// id, a link's journal_entry_id) is ignored, NULL is an absent optional, integers are range-checked
// and enums come from their numbers. A row its model refuses is Corrupt. These read query results,
// which throws: call them only inside guarded().

#include "generated/cpp/boxpp/StorageFailure.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>

#include <string_view>

namespace ledger::pg
{

// A row of `table` that breaks its model.
boxpp::StorageFailure corrupt(std::string_view table, const std::string& why) noexcept;

// A row id (BIGINT) as its strong type (AccountId, JournalEntryId, TransferId); a negative one or one
// the type refuses is Corrupt.
template<class Id>
boxpp::StorageResult<Id> idFrom(std::int64_t raw, std::string_view table) noexcept;

// The first row of a query's result, or nullptr when there is none (sqlpp11's front() on an empty
// result is undefined). Valid while `rows` lives and isn't advanced.
template<class Rows>
auto firstRow(Rows& rows);

// One result row read into the model `Validator` builds.
template<class Validator, class Row>
boxpp::StorageResult<ModelOf<Validator>> modelFrom(const Row& row, std::string_view table) noexcept;

// Every row of a result read into its model and handed to add(row, model), in order; the first row
// that breaks its model, or that add() refuses (a boxpp::StorageResult<void> with a failure), fails the read.
template<class Validator, class Rows, class AddRow>
boxpp::StorageResult<void> eachModel(Rows&& result, std::string_view table, AddRow&& add);

// Every row of a result as its model.
template<class Validator, class Rows>
boxpp::StorageResult<std::vector<ModelOf<Validator>>> modelsFrom(Rows&& result, std::string_view table);

// The first row of a result as its model, if there is one.
template<class Validator, class Rows>
boxpp::StorageResult<std::optional<ModelOf<Validator>>> firstModel(Rows&& result, std::string_view table);

// The journal entry ids a query of ledger_journal_entry_link selected (its journal_entry_id column),
// in order.
template<class Rows>
boxpp::StorageResult<std::vector<JournalEntryId>> journalEntryIdsFrom(Rows&& result);

} // namespace ledger::pg

#include "ledger/storage/detail/PostgresRows.tpp"
