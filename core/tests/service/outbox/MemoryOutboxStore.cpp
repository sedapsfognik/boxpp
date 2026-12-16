#include "service/outbox/MemoryOutboxStore.hpp"

#include "generated/cpp/boxpp/OutboxCallDataValidator.hpp"

namespace boxpp::test
{

StorageResult<void> MemoryOutboxStore::begin(const std::chrono::milliseconds /*lockTimeout*/) noexcept
{
  savedCalls_    = calls_;
  savedStatuses_ = statuses_;
  savedDue_      = due_;
  return StorageResult<void>::of();
}

StorageResult<void> MemoryOutboxStore::commit() noexcept
{
  ++commits_;
  return StorageResult<void>::of();
}

void MemoryOutboxStore::rollback() noexcept
{
  calls_    = savedCalls_;
  statuses_ = savedStatuses_;
  due_      = savedDue_;
  ++rollbacks_;
}

StorageResult<std::int64_t> MemoryOutboxStore::add(const NewOutboxCallData& call) noexcept
{
  const std::int64_t id                  = nextId_++;
  const CreateResult<OutboxCallData> row = OutboxCallDataValidator::create(OutboxCallData::Fields{
    id,
    call.client(),
    call.endpoint(),
    call.request(),
    call.ordering_key(),
    0,
    std::nullopt,
  });
  if (!row.model)
  {
    return StorageResult<std::int64_t>::ofError(StorageErrorType::Corrupt, row.error.value_or("refused"));
  }

  calls_.insert_or_assign(id, *row.model);
  statuses_.insert_or_assign(id, OutboxStatus::Pending);
  due_.insert_or_assign(id, now_);
  return StorageResult<std::int64_t>::of(id);
}

StorageResult<std::vector<std::int64_t>> MemoryOutboxStore::dueCalls(const std::uint32_t limit) noexcept
{
  std::vector<std::int64_t> ids;
  for (const auto& [id, call] : calls_)
  {
    if (ids.size() < limit && statusOf(id) == OutboxStatus::Pending && dueAt(id) <= now_ && firstOfItsKey(call))
    {
      ids.push_back(id);
    }
  }

  return StorageResult<std::vector<std::int64_t>>::of(std::move(ids));
}

StorageResult<std::optional<OutboxCallData>> MemoryOutboxStore::lockDeliverable(const std::int64_t id) noexcept
{
  const auto found = calls_.find(id);
  if (found == calls_.end() || statusOf(id) != OutboxStatus::Pending || heldElsewhere_.count(id) != 0 || !firstOfItsKey(found->second))
  {
    return StorageResult<std::optional<OutboxCallData>>::of(std::nullopt);
  }

  return StorageResult<std::optional<OutboxCallData>>::of(std::optional<OutboxCallData>(found->second));
}

StorageResult<void> MemoryOutboxStore::markDelivered(const std::int64_t id) noexcept
{
  const auto found = calls_.find(id);
  if (found == calls_.end())
  {
    return StorageResult<void>::ofError(StorageErrorType::Unavailable, "no call " + std::to_string(id));
  }

  calls_.insert_or_assign(id, changed(found->second, found->second.attempts() + 1, std::nullopt));
  statuses_.insert_or_assign(id, OutboxStatus::Delivered);
  return StorageResult<void>::of();
}

StorageResult<void> MemoryOutboxStore::markRefused(const std::int64_t id, const std::string& reason) noexcept
{
  const auto found = calls_.find(id);
  if (found == calls_.end())
  {
    return StorageResult<void>::ofError(StorageErrorType::Unavailable, "no call " + std::to_string(id));
  }

  calls_.insert_or_assign(id, changed(found->second, found->second.attempts() + 1, reason));
  statuses_.insert_or_assign(id, OutboxStatus::Refused);
  return StorageResult<void>::of();
}

StorageResult<void> MemoryOutboxStore::markRetry(const std::int64_t id, const std::string& error, const std::chrono::milliseconds after) noexcept
{
  const auto found = calls_.find(id);
  if (found == calls_.end())
  {
    return StorageResult<void>::ofError(StorageErrorType::Unavailable, "no call " + std::to_string(id));
  }

  calls_.insert_or_assign(id, changed(found->second, found->second.attempts() + 1, error));
  due_.insert_or_assign(id, now_ + after);
  return StorageResult<void>::of();
}

void MemoryOutboxStore::advance(const std::chrono::milliseconds by) noexcept
{
  now_ += by;
}

void MemoryOutboxStore::holdElsewhere(const std::int64_t id) noexcept
{
  heldElsewhere_.insert(id);
}

std::optional<OutboxStatus> MemoryOutboxStore::statusOf(const std::int64_t id) const noexcept
{
  const auto found = statuses_.find(id);
  return found == statuses_.end() ? std::nullopt : std::optional<OutboxStatus>(found->second);
}

std::uint32_t MemoryOutboxStore::attemptsOf(const std::int64_t id) const noexcept
{
  const auto found = calls_.find(id);
  return found == calls_.end() ? 0 : found->second.attempts();
}

std::optional<std::string> MemoryOutboxStore::lastErrorOf(const std::int64_t id) const noexcept
{
  const auto found = calls_.find(id);
  return found == calls_.end() ? std::nullopt : found->second.last_error();
}

std::chrono::milliseconds MemoryOutboxStore::dueAt(const std::int64_t id) const noexcept
{
  const auto found = due_.find(id);
  return found == due_.end() ? std::chrono::milliseconds{0} : found->second;
}

std::uint32_t MemoryOutboxStore::commits() const noexcept
{
  return commits_;
}

std::uint32_t MemoryOutboxStore::rollbacks() const noexcept
{
  return rollbacks_;
}

OutboxCallData MemoryOutboxStore::changed(const OutboxCallData& call, const std::uint32_t attempts, const std::optional<std::string>& error) noexcept
{
  const CreateResult<OutboxCallData> row = OutboxCallDataValidator::create(OutboxCallData::Fields{
    call.id(),
    call.client(),
    call.endpoint(),
    call.request(),
    call.ordering_key(),
    attempts,
    error,
  });
  return row.model ? *row.model : call;
}

bool MemoryOutboxStore::firstOfItsKey(const OutboxCallData& call) const noexcept
{
  if (!call.ordering_key())
  {
    return true;
  }

  for (const auto& [id, other] : calls_)
  {
    if (id < call.id() && other.ordering_key() == call.ordering_key() && statusOf(id) == OutboxStatus::Pending)
    {
      return false;
    }
  }

  return true;
}

} // namespace boxpp::test
