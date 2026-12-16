#pragma once

// boxpp::StorageFailure, made: the builder a storage reports its failures with.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <string>

#include <string_view>

namespace boxpp
{

/// A storage failure from its fault and words; empty words read "storage failure".
StorageFailure storageFailure(StorageFault fault, const std::string& message) noexcept;

/// Failed, "<database> is not connected": its pool lent no connection.
StorageFailure notConnected(std::string_view database) noexcept;

} // namespace boxpp
