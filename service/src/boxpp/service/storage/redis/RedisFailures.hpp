#pragma once

// What Redis (through redis++) failed with, as a StorageFailure: the one place a storage tells a lost
// connection from a refused command.

#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <exception>

#include <string_view>

namespace boxpp
{

/// What redis++ threw, as the storage failure it is, the message naming the store ("redis 'cache': …"):
/// a refused command (a reply error: a wrong type, the server out of memory) Rejected; an aborted
/// optimistic transaction (a watched key changed) Retryable; a lost, closed or timed-out connection and
/// anything else Failed.
StorageFailure redisFailure(std::string_view store, const std::exception& error) noexcept;

} // namespace boxpp
