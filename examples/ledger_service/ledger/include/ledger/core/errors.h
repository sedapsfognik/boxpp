#pragma once

#include <stdexcept>
#include <string>

namespace ledger
{

// Any storage failure.
class StorageError : public std::runtime_error
{
public:
  using std::runtime_error::runtime_error;
};

// Deadlock or lock-wait timeout: the whole transaction must be retried. Ledger::post retries it
// itself; Ledger::postInTransaction surfaces it so the caller retries its whole transaction
// (Appendix B, B7).
class RetryableError : public StorageError
{
public:
  using StorageError::StorageError;
};

// A journal entry with this idempotency key (or reversing this entry) was inserted concurrently.
class DuplicateEntryError : public StorageError
{
public:
  using StorageError::StorageError;
};

// The `seq` guard failed: an account changed although we held its lock. Means a write bypassed
// the engine. Never retried silently.
class ConcurrencyViolation : public StorageError
{
public:
  using StorageError::StorageError;
};

} // namespace ledger
