#pragma once

#include "StorageFailure.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <optional>
#include <string>

namespace ledger
{

// What a storage call with no value returned: nullopt is success, a StorageFailure says why not.
using StorageStatus = std::optional<StorageFailure>;

// A storage failure (a generated model, protocol/spec/models/core/StorageFailure.yaml) from its
// fault and words. Empty or over-long words still make a failure (cut, or "storage failure"): a
// failure always reaches its caller.
StorageFailure storageFailure(StorageFault fault, const std::string& words) noexcept;

} // namespace ledger
