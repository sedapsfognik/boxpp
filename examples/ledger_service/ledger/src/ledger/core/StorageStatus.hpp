#pragma once

#include "StorageFailure.hpp"

#include <optional>

namespace ledger
{

// What a storage call with no value returned: nullopt is success, a StorageFailure says why not.
using StorageStatus = std::optional<StorageFailure>;

} // namespace ledger
