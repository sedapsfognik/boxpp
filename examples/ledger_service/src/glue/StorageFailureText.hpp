#pragma once

#include "generated/cpp/models/core/StorageFailure.hpp"

#include <string>

namespace ledger_service
{

// A storage failure in words, for a log line or an answer: "<fault>: <message>".
std::string storageFailureText(const StorageFailure& failure) noexcept;

} // namespace ledger_service
