#pragma once

// A storage's edge. The engine and the storages share the protocol's models (engine/storage.h), so
// there is nothing to convert: a storage keeps and hands out the generated `…Data` models
// themselves. What is left is the one rule for a model a storage builds from what it stored: one its
// validator refuses is a Corrupt storage failure, never a value.

#include "ledger/core/Errors.hpp"

#include <utility>

namespace ledger
{

// A model built at a storage's edge (`stored(made(AccountDataValidator::create(fields)))`): a row
// that breaks its model is Corrupt.
template<class T>
StorageResult<T> stored(Result<T> built) noexcept
{
  if (!built.value)
  {
    return StorageResult<T>::fail(StorageFault::Corrupt, "a stored row breaks its model: " + built.error);
  }
  return StorageResult<T>::of(std::move(*built.value));
}

} // namespace ledger
