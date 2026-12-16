#include "service/outbox/ScriptedSender.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>

namespace boxpp::test
{

ScriptedSender::ScriptedSender(std::string client, std::vector<Delivery> script) noexcept : client_(std::move(client)), script_(std::move(script))
{
}

std::string ScriptedSender::client() const noexcept
{
  return client_;
}

Delivery ScriptedSender::send(const OutboxCallData& call) const noexcept
{
  const std::uint64_t turn = sent_.size();
  sent_.push_back(call.id());
  if (const Delivery* const next = elementAt(script_, turn))
  {
    return *next;
  }

  const Delivery* const last = lastOf(script_);
  return last ? *last : delivered();
}

const std::vector<std::int64_t>& ScriptedSender::sent() const noexcept
{
  return sent_;
}

} // namespace boxpp::test
