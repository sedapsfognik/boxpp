#pragma once

// Rows → models: a PostgreSQL result row read into its generated model by the model's validator,
// through boxpp's row reader (PostgresSqlppRowReader). The columns carry the model's field names; a
// column the model doesn't have is ignored, NULL is an absent optional, integers are range-checked,
// enums come from their numbers and JSON columns feed array and nested fields. A row its model refuses
// is Corrupt. Reading a result throws (sqlpp11): call these only inside guardedPostgres().
//
//   return boxpp::guardedPostgres<std::vector<NoteData>>("postgres 'notes'",
//     [&] { return boxpp::modelsFrom<NoteDataValidator>(connection(select(all_of(notes)).from(notes)…), "notes"); });

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/model/ModelValidator.hpp>
#include <boxpp/service/storage/StorageResult.hpp>

#include <string_view>

namespace boxpp
{

/// A row of `table` that breaks its model.
StorageFailure corrupt(std::string_view table, const std::string& why) noexcept;

/// A row id (BIGINT) as its strong type; a negative one or one the type refuses is Corrupt.
template<typename Id>
StorageResult<Id> idFrom(std::int64_t raw, std::string_view table) noexcept;

/// The first row of a query's result, or nullptr when there is none (sqlpp11's front() on an empty
/// result is undefined). Valid while `rows` lives and isn't advanced.
template<typename Rows>
auto firstRow(Rows& rows);

/// One result row read into the model `Validator` builds.
template<typename Validator, typename Row>
StorageResult<ModelOf<Validator>> modelFrom(const Row& row, std::string_view table) noexcept;

/// Every row of a result read into its model and handed to add(row, model), in order; the first row
/// that breaks its model, or that add() refuses (a StorageResult<void> that isn't ok()), fails the read.
template<typename Validator, typename Rows, typename AddRow>
StorageResult<void> eachModel(Rows&& result, std::string_view table, AddRow&& add);

/// Every row of a result as its model.
template<typename Validator, typename Rows>
StorageResult<std::vector<ModelOf<Validator>>> modelsFrom(Rows&& result, std::string_view table);

/// The first row of a result as its model, if there is one.
template<typename Validator, typename Rows>
StorageResult<std::optional<ModelOf<Validator>>> firstModel(Rows&& result, std::string_view table);

} // namespace boxpp

#include <boxpp/service/storage/postgres/PostgresRows.tpp>
