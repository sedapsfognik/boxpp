#pragma once

// boxpp::StorageError, made: the builder a storage reports its failures with.

#include "generated/cpp/boxpp/StorageError.hpp"

#include <string>

#include <string_view>

namespace boxpp
{

/// A storage failure from its type and words; empty words read "storage failure".
StorageError storageError(StorageErrorType type, const std::string& message) noexcept;

/// Unavailable, "<database> is not connected": its pool lent no connection.
StorageError notConnected(std::string_view database) noexcept;

} // namespace boxpp
