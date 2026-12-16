#pragma once

#include "ledger/core/AsResult.hpp"
#include "ledger/core/StorageResultAccess.hpp"

#include <utility>

#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>

// `auto` here names only a sqlpp11 type (a result, one of its rows, an iterator over them), whose
// name is the library's own operation.

namespace ledger::pg
{

template<class Rows>
auto firstRow(Rows& rows)
{
  auto it = rows.begin();
  return it == rows.end() ? nullptr : &*it;
}

template<class Validator, class Row>
StorageResult<ModelOf<Validator>> modelFrom(const Row& row, const std::string_view table) noexcept
{
  boxpp::PostgresSqlppRowReader reader(row); // not const: a validator reads through a mutable reader
  const Result<ModelOf<Validator>> model = asResult(Validator::read(reader));
  return model.value ? StorageResult<ModelOf<Validator>>::of(*model.value) : StorageResult<ModelOf<Validator>>::fail(corrupt(table, model.error));
}

template<class Validator, class Rows, class AddRow>
StorageStatus eachModel(Rows&& result, const std::string_view table, AddRow&& add)
{
  for (const auto& row : result)
  {
    const StorageResult<ModelOf<Validator>> model = modelFrom<Validator>(row, table);
    if (!model.ok())
    {
      return failureOf(model);
    }

    if (const StorageStatus refused = add(row, *model.value))
    {
      return refused;
    }
  }

  return std::nullopt;
}

template<class Validator, class Rows>
StorageResult<std::vector<ModelOf<Validator>>> modelsFrom(Rows&& result, const std::string_view table)
{
  std::vector<ModelOf<Validator>> models;
  const StorageStatus failed = eachModel<Validator>(std::forward<Rows>(result),
                                                    table,
                                                    [&models](const auto&, const ModelOf<Validator>& model) noexcept -> StorageStatus
                                                    {
                                                      models.push_back(model);
                                                      return std::nullopt;
                                                    });
  return failed ? StorageResult<std::vector<ModelOf<Validator>>>::fail(*failed) : StorageResult<std::vector<ModelOf<Validator>>>::of(std::move(models));
}

template<class Validator, class Rows>
StorageResult<std::optional<ModelOf<Validator>>> firstModel(Rows&& result, const std::string_view table)
{
  const auto* const row = firstRow(result);
  if (!row)
  {
    return StorageResult<std::optional<ModelOf<Validator>>>::of(std::nullopt);
  }

  const StorageResult<ModelOf<Validator>> model = modelFrom<Validator>(*row, table);
  return model.ok() ? StorageResult<std::optional<ModelOf<Validator>>>::of(*model.value)
                    : StorageResult<std::optional<ModelOf<Validator>>>::fail(failureOf(model));
}

template<class Rows>
StorageResult<std::vector<JournalEntryId>> journalEntryIdsFrom(Rows&& result)
{
  std::vector<JournalEntryId> ids;
  for (const auto& row : result)
  {
    const StorageResult<JournalEntryId> id = idFrom<JournalEntryId>(row.journalEntryId.value(), "ledger_journal_entry_link");
    if (!id.ok())
    {
      return StorageResult<std::vector<JournalEntryId>>::fail(failureOf(id));
    }

    ids.push_back(*id.value);
  }

  return StorageResult<std::vector<JournalEntryId>>::of(std::move(ids));
}

} // namespace ledger::pg
