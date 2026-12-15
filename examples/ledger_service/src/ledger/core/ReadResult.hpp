#pragma once

#include "ledger/core/StorageResult.hpp"

namespace ledger
{

// What one of the ledger's reads (committed data) returned: it answers as the storage does.
template<class T>
using ReadResult = StorageResult<T>;

} // namespace ledger
