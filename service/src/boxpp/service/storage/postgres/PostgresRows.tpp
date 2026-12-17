#pragma once

#include <utility>

#include <boxpp/adapters/sql/PostgresSqlppRowReader.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/types/ValueResult.hpp>

// `auto` here names only a sqlpp11 type (a result, one of its rows, an iterator over them), whose
// name is the library's own operation.
namespace boxpp
{

template<typename Id>
StorageResult<Id> idFrom(const std::int64_t raw, const std::string_view table) noexcept
{
  if (raw < 0)
  {
    return StorageResult<Id>::ofError(corrupt(table, "a negative id"));
  }

  const ValueResult<Id> id = Id::create(static_cast<std::uint64_t>(raw));
  return id.value ? StorageResult<Id>::of(*id.value) : StorageResult<Id>::ofError(corrupt(table, id.error.value_or("refused")));
}

template<typename Rows>
auto firstRow(Rows& rows)
{
  auto it = rows.begin();
  return it == rows.end() ? nullptr : &*it;
}

template<typename Validator, typename Row>
StorageResult<ModelOf<Validator>> modelFrom(const Row& row, const std::string_view table) noexcept
{
  PostgresSqlppRowReader reader(row); // not const: a validator reads through a mutable reader
  const typename Validator::CreateResult made = Validator::read(reader);
  if (!made.model)
  {
    return StorageResult<ModelOf<Validator>>::ofError(corrupt(table, made.error.value_or("refused")));
  }

  return StorageResult<ModelOf<Validator>>::of(*made.model);
}

template<typename Validator, typename Rows, typename AddRow>
StorageResult<void> eachModel(Rows&& result, const std::string_view table, AddRow&& add)
{
  for (const auto& row : result)
  {
    const StorageResult<ModelOf<Validator>> model = modelFrom<Validator>(row, table);
    if (!model.ok())
    {
      return StorageResult<void>::ofError(errorOf(model));
    }

    if (const StorageResult<void> refused = add(row, *model.value); !refused.ok())
    {
      return refused;
    }
  }

  return StorageResult<void>::of();
}

template<typename Validator, typename Rows>
StorageResult<std::vector<ModelOf<Validator>>> modelsFrom(Rows&& result, const std::string_view table)
{
  std::vector<ModelOf<Validator>> models;

  const StorageResult<void> read = eachModel<Validator>(std::forward<Rows>(result),
                                                        table,
                                                        [&models](const auto&, const ModelOf<Validator>& model) noexcept -> StorageResult<void>
                                                        {
                                                          models.push_back(model);
                                                          return StorageResult<void>::of();
                                                        });

  return read.ok() ? StorageResult<std::vector<ModelOf<Validator>>>::of(std::move(models))
                   : StorageResult<std::vector<ModelOf<Validator>>>::ofError(errorOf(read));
}

template<typename Validator, typename Rows>
StorageResult<std::optional<ModelOf<Validator>>> firstModel(Rows&& result, const std::string_view table)
{
  const auto* const row = firstRow(result);
  if (!row)
  {
    return StorageResult<std::optional<ModelOf<Validator>>>::of(std::nullopt);
  }

  const StorageResult<ModelOf<Validator>> model = modelFrom<Validator>(*row, table);
  return model.ok() ? StorageResult<std::optional<ModelOf<Validator>>>::of(*model.value)
                    : StorageResult<std::optional<ModelOf<Validator>>>::ofError(errorOf(model));
}

} // namespace boxpp
