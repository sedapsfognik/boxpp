#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <boxpp/service/outbox/OutboxSender.hpp>

namespace boxpp::test
{

/// A sender for OutboxDelivery's tests: answers each call with the next verdict of its script (the last
/// one again once the script ends) and records the ids it was given, in order.
class ScriptedSender final : public OutboxSender
{
public:
  ScriptedSender(std::string client, std::vector<Delivery> script) noexcept;

  std::string client() const noexcept override;
  Delivery send(const OutboxCallData& call) const noexcept override;

  /// The ids of the calls sent, in order.
  const std::vector<std::int64_t>& sent() const noexcept;

private:
  const std::string client_;
  const std::vector<Delivery> script_;
  mutable std::vector<std::int64_t> sent_; // a test's record: send() is const, as a sender's is
};

} // namespace boxpp::test
