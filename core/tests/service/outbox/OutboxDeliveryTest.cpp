// boxpp/service/outbox: how at-least-once calls are delivered (OutboxDelivery over an in-memory
// boxpp_outbox), and the default verdict on an answer (deliveryOf).

#include "generated/cpp/boxpp/NewOutboxCallDataValidator.hpp"
#include "service/outbox/MemoryOutboxStore.hpp"
#include "service/outbox/ScriptedSender.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/outbox/Deliveries.hpp>
#include <boxpp/service/outbox/OutboxDelivery.hpp>
#include <gtest/gtest.h>
#include <settings/OutboxSettingsValidator.hpp>

namespace
{

using std::chrono::milliseconds;

const std::string kLedger = "LedgerService/admin";

OutboxSettings settings() noexcept
{
  // interval, batch, first_backoff, max_backoff, loud_after, lock_timeout
  const boxpp::CreateResult<OutboxSettings> made =
    OutboxSettingsValidator::create(OutboxSettings::Fields{milliseconds(1000), 10, milliseconds(100), milliseconds(1000), 3, milliseconds(2000)});
  EXPECT_TRUE(made.model);
  return *made.model;
}

std::int64_t written(boxpp::test::MemoryOutboxStore& store, const std::string& client, const std::optional<std::string>& key) noexcept
{
  const boxpp::CreateResult<boxpp::NewOutboxCallData> call =
    boxpp::NewOutboxCallDataValidator::create(boxpp::NewOutboxCallData::Fields{client, "httpAdminPostDepositApprove", "{\"body\":[]}", key});
  EXPECT_TRUE(call.model);
  const boxpp::StorageResult<std::int64_t> id = store.add(*call.model);
  EXPECT_TRUE(id.value);
  return id.value.value_or(0);
}

// An onRefused that records the calls it got and their reasons, and answers `answer`.
boxpp::OutboxDelivery::RefusalHook
recordingInto(std::vector<std::int64_t>& calls, std::vector<std::string>& reasons, const std::optional<boxpp::ServiceError>& answer) noexcept
{
  return [&calls, &reasons, &answer](const boxpp::OutboxCallData& call, const boxpp::Delivery& refusal)
  {
    calls.push_back(call.id());
    reasons.push_back(refusal.reason().value_or(""));
    return answer;
  };
}

} // namespace

TEST(OutboxDeliveryTest, ADeliveredCallIsDone)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, kLedger, std::nullopt);

  EXPECT_TRUE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Delivered));
  EXPECT_EQ(store.attemptsOf(id), 1u);
  EXPECT_EQ(ledger.sent(), std::vector<std::int64_t>{id});
  EXPECT_EQ(store.commits(), 1u);
  // Never sent again: not due, not deliverable.
  EXPECT_FALSE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(ledger.sent().size(), 1u);
  EXPECT_TRUE(refusedCalls.empty());
}

TEST(OutboxDeliveryTest, ARetryWaitsItsBackoffWhichDoublesUpToTheLongest)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::retry("HTTP 503")});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, kLedger, std::nullopt);

  EXPECT_FALSE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.attemptsOf(id), 1u);
  EXPECT_EQ(store.lastErrorOf(id), std::optional<std::string>("HTTP 503"));
  EXPECT_EQ(store.dueAt(id), milliseconds(100));

  // Not due yet: the retry job doesn't send it.
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(ledger.sent().size(), 1u);

  store.advance(milliseconds(100));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(ledger.sent().size(), 2u);
  EXPECT_EQ(store.dueAt(id), milliseconds(100 + 200));

  EXPECT_EQ(delivery.backoffAfter(1), milliseconds(100));
  EXPECT_EQ(delivery.backoffAfter(2), milliseconds(200));
  EXPECT_EQ(delivery.backoffAfter(4), milliseconds(800));
  EXPECT_EQ(delivery.backoffAfter(5), milliseconds(1000));
  EXPECT_EQ(delivery.backoffAfter(60), milliseconds(1000));
}

TEST(OutboxDeliveryTest, ACallNeverGivesUpOnItsOwn)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::retry("no answer")});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, kLedger, std::nullopt);

  for (std::uint32_t run = 0; run < 25; ++run)
  {
    store.advance(milliseconds(1000));
    delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer));
  }

  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.attemptsOf(id), 25u);
  EXPECT_TRUE(refusedCalls.empty());
}

TEST(OutboxDeliveryTest, ARefusalEndsTheCallAndRunsOnRefusedInItsTransaction)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::refused("InsufficientFunds")});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, kLedger, "payment-1");

  EXPECT_FALSE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Refused));
  EXPECT_EQ(store.lastErrorOf(id), std::optional<std::string>("InsufficientFunds"));
  EXPECT_EQ(refusedCalls, std::vector<std::int64_t>{id});
  EXPECT_EQ(refusedReasons, std::vector<std::string>{"InsufficientFunds"});
  EXPECT_EQ(store.commits(), 1u);

  store.advance(milliseconds(5000));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(ledger.sent().size(), 1u);
}

TEST(OutboxDeliveryTest, AFailingOnRefusedRollsTheRefusalBack)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::refused("InsufficientFunds")});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  refusalAnswer         = boxpp::unavailable("postgres 'billing' busy");
  const std::int64_t id = written(store, kLedger, std::nullopt);

  EXPECT_FALSE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.attemptsOf(id), 0u);
  EXPECT_EQ(store.commits(), 0u);
  EXPECT_EQ(store.rollbacks(), 1u);

  // Sent again: refused again, and this time onRefused holds.
  refusalAnswer = std::nullopt;
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Refused));
  EXPECT_EQ(refusedCalls.size(), 2u);
}

TEST(OutboxDeliveryTest, OneOrderingKeysCallsGoInOrder)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::retry("HTTP 503"), boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t first  = written(store, kLedger, "payment-1");
  const std::int64_t second = written(store, kLedger, "payment-1");
  const std::int64_t other  = written(store, kLedger, "payment-2");

  // The commit's deliveries, in order: the first isn't delivered, so the second waits behind it.
  EXPECT_FALSE(delivery.deliver(store, first, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_FALSE(delivery.deliver(store, second, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_TRUE(delivery.deliver(store, other, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{first, other}));
  EXPECT_EQ(store.attemptsOf(second), 0u);

  // The retry job sends the head of the key first; the second follows on the next run.
  store.advance(milliseconds(100));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{first, other, first, second}));
  EXPECT_EQ(store.statusOf(second), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Delivered));
}

TEST(OutboxDeliveryTest, ACallAnotherWorkerHoldsIsSkipped)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t held = written(store, kLedger, std::nullopt);
  const std::int64_t free = written(store, kLedger, std::nullopt);
  store.holdElsewhere(held);

  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), std::vector<std::int64_t>{free});
  EXPECT_EQ(store.statusOf(held), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
}

TEST(OutboxDeliveryTest, ACallOfAClientWithoutASenderIsRetried)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, "AccountService/private", std::nullopt);

  EXPECT_FALSE(delivery.deliver(store, id, recordingInto(refusedCalls, refusedReasons, refusalAnswer)));
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.lastErrorOf(id), std::optional<std::string>("no sender for the client AccountService/private"));
  EXPECT_TRUE(ledger.sent().empty());
}

TEST(OutboxDeliveryTest, TheRetryJobTakesAtMostItsBatch)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  for (std::uint32_t call = 0; call < 25; ++call)
  {
    written(store, kLedger, std::nullopt);
  }

  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 10u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 10u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 5u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
}

TEST(DeliveriesTest, TheDefaultVerdictComesFromTheStatus)
{
  EXPECT_EQ(boxpp::deliveryOf(200, std::nullopt).kind(), boxpp::DeliveryKind::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(204, std::nullopt).kind(), boxpp::DeliveryKind::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(207, std::nullopt).kind(), boxpp::DeliveryKind::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(0, "connection refused").kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(0, "connection refused").reason(), std::optional<std::string>("connection refused"));
  EXPECT_EQ(boxpp::deliveryOf(500, std::nullopt).kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(503, "HTTP 503").kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(408, std::nullopt).kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(429, std::nullopt).kind(), boxpp::DeliveryKind::Retry);
  // The credential is applied at send time: a wrong or rotating key is retried, not refused.
  EXPECT_EQ(boxpp::deliveryOf(401, "HTTP 401: no key").kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(403, std::nullopt).kind(), boxpp::DeliveryKind::Retry);
  EXPECT_EQ(boxpp::deliveryOf(400, "HTTP 400: bad").kind(), boxpp::DeliveryKind::Refused);
  EXPECT_EQ(boxpp::deliveryOf(404, std::nullopt).kind(), boxpp::DeliveryKind::Refused);
  EXPECT_EQ(boxpp::deliveryOf(404, std::nullopt).reason(), std::optional<std::string>("HTTP 404"));
  EXPECT_EQ(boxpp::deliveryText(boxpp::retry("HTTP 503")), "Retry: HTTP 503");
  EXPECT_EQ(boxpp::deliveryText(boxpp::delivered()), "Delivered");
}
