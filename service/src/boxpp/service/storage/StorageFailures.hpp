#pragma once

// boxpp::StorageFailure, made: the builder a storage reports its failures with.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <string>

namespace boxpp
{

/// A storage failure from its fault and words; empty words read "storage failure".
StorageFailure storageFailure(StorageFault fault, const std::string& message) noexcept;

} // namespace boxpp
