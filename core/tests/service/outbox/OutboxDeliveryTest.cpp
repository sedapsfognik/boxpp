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
const milliseconds kLease(5000);

OutboxSettings settings() noexcept
{
  // interval, batch, first_backoff, max_backoff, loud_after, lock_timeout, lease
  const boxpp::CreateResult<OutboxSettings> made =
    OutboxSettingsValidator::create(OutboxSettings::Fields{milliseconds(1000), 10, milliseconds(100), milliseconds(1000), 3, milliseconds(2000), kLease});
  EXPECT_TRUE(made.model);
  return *made.model;
}

// The calls one transaction writes: one per ordering key given (std::nullopt: none), in that order.
std::vector<boxpp::OutboxStore::Written>
writtenTogether(boxpp::test::MemoryOutboxStore& store, const std::string& client, const std::vector<std::optional<std::string>>& keys) noexcept
{
  std::vector<boxpp::NewOutboxCallData> calls;
  for (const std::optional<std::string>& key : keys)
  {
    const boxpp::CreateResult<boxpp::NewOutboxCallData> call =
      boxpp::NewOutboxCallDataValidator::create(boxpp::NewOutboxCallData::Fields{client, "httpAdminPostDepositApprove", "{\"body\":[]}", key});
    EXPECT_TRUE(call.model);
    calls.push_back(*call.model);
  }

  const boxpp::StorageResult<std::vector<boxpp::OutboxStore::Written>> added = store.add(calls, kLease);
  EXPECT_TRUE(added.value);
  EXPECT_EQ(added.value->size(), keys.size());
  return *added.value;
}

// A transaction that writes one call.
boxpp::OutboxStore::Written written(boxpp::test::MemoryOutboxStore& store, const std::string& client, const std::optional<std::string>& key) noexcept
{
  return writtenTogether(store, client, {key}).at(0);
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
  const boxpp::OutboxStore::Written call = written(store, kLedger, std::nullopt);

  // The commit's worker sends it as it holds it: no claim, no transaction; delivered, it is removed.
  EXPECT_FALSE(call.held);
  EXPECT_EQ(delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 1u);
  EXPECT_EQ(store.statusOf(call.call.id()), std::nullopt);
  EXPECT_EQ(ledger.sent(), std::vector<std::int64_t>{call.call.id()});
  EXPECT_EQ(store.commits(), 0u);
  // Never sent again.
  store.advance(kLease);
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
  const boxpp::OutboxStore::Written call = written(store, kLedger, std::nullopt);
  const std::int64_t id                  = call.call.id();

  EXPECT_EQ(delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 0u);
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
  const boxpp::OutboxStore::Written call = written(store, kLedger, std::nullopt);

  delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer));
  for (std::uint32_t run = 1; run < 25; ++run)
  {
    store.advance(milliseconds(1000));
    delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer));
  }

  EXPECT_EQ(store.statusOf(call.call.id()), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.attemptsOf(call.call.id()), 25u);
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
  const boxpp::OutboxStore::Written call = written(store, kLedger, "payment-1");
  const std::int64_t id                  = call.call.id();

  EXPECT_EQ(delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 0u);
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Refused));
  EXPECT_EQ(store.lastErrorOf(id), std::optional<std::string>("InsufficientFunds"));
  EXPECT_EQ(refusedCalls, std::vector<std::int64_t>{id});
  EXPECT_EQ(refusedReasons, std::vector<std::string>{"InsufficientFunds"});
  EXPECT_EQ(store.commits(), 1u);

  // Never sent again, and it holds no later call of its key back.
  store.advance(kLease);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(ledger.sent().size(), 1u);
  EXPECT_FALSE(written(store, kLedger, "payment-1").held);
}

TEST(OutboxDeliveryTest, AFailingOnRefusedRollsTheRefusalBack)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::refused("InsufficientFunds")});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  refusalAnswer                          = boxpp::unavailable("postgres 'billing' busy");
  const boxpp::OutboxStore::Written call = written(store, kLedger, std::nullopt);
  const std::int64_t id                  = call.call.id();

  EXPECT_EQ(delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 0u);
  EXPECT_EQ(store.statusOf(id), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.attemptsOf(id), 0u);
  EXPECT_EQ(store.commits(), 0u);
  EXPECT_EQ(store.rollbacks(), 1u);

  // Due again at once (not after its lease): sent again, refused again, and this time onRefused holds.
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
  // One transaction: the second call of the key follows the first, whose row doesn't hold it back.
  const std::vector<boxpp::OutboxStore::Written> calls = writtenTogether(store, kLedger, {"payment-1", "payment-1", "payment-2"});
  const boxpp::OutboxStore::Written& first             = calls.at(0);
  const boxpp::OutboxStore::Written& second            = calls.at(1);
  const boxpp::OutboxStore::Written& other             = calls.at(2);
  EXPECT_FALSE(second.held);
  EXPECT_LT(first.call.id(), second.call.id());

  // The commit's batch, in order: the first isn't delivered, so the second isn't sent; another key goes on.
  EXPECT_EQ(delivery.deliver(store, {first.call, second.call, other.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 1u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{first.call.id(), other.call.id()}));
  EXPECT_EQ(store.attemptsOf(second.call.id()), 0u);
  EXPECT_EQ(store.dueAt(second.call.id()), milliseconds(0));

  // Due, the second still waits behind the first: the retry job sends the first, then the second.
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  store.advance(milliseconds(100));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{first.call.id(), other.call.id(), first.call.id(), second.call.id()}));
  EXPECT_EQ(store.statusOf(second.call.id()), std::nullopt);
}

TEST(OutboxDeliveryTest, ACallWrittenBehindAPendingOneOfItsKeyIsTheRetryJobs)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  // Two transactions: the second writes while the first's call is still being sent.
  const boxpp::OutboxStore::Written first  = written(store, kLedger, "payment-1");
  const boxpp::OutboxStore::Written second = written(store, kLedger, "payment-1");
  EXPECT_FALSE(first.held);
  EXPECT_TRUE(second.held);
  EXPECT_EQ(store.dueAt(second.call.id()), milliseconds(0));

  // Due at once, but not before the first: the retry job leaves it while the first is pending.
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_EQ(delivery.deliver(store, {first.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{first.call.id(), second.call.id()}));
}

TEST(OutboxDeliveryTest, ATransactionsCallsBehindAPendingOneOfTheirKeyAllWait)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const boxpp::OutboxStore::Written older              = written(store, kLedger, "payment-1");
  const std::vector<boxpp::OutboxStore::Written> later = writtenTogether(store, kLedger, {"payment-1", "payment-1", "payment-2"});

  // Both of the key's calls wait for the older one; the other key's is its writer's.
  EXPECT_TRUE(later.at(0).held);
  EXPECT_TRUE(later.at(1).held);
  EXPECT_FALSE(later.at(2).held);
  EXPECT_EQ(delivery.deliver(store, {older.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{older.call.id(), later.at(0).call.id(), later.at(1).call.id()}));
}

TEST(OutboxDeliveryTest, ACallAnotherWorkerHoldsIsSkipped)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t held = written(store, kLedger, std::nullopt).call.id();
  const std::int64_t free = written(store, kLedger, std::nullopt).call.id();
  store.advance(kLease);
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
  const boxpp::OutboxStore::Written call = written(store, "AccountService/private", std::nullopt);

  EXPECT_EQ(delivery.deliver(store, {call.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 0u);
  EXPECT_EQ(store.statusOf(call.call.id()), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
  EXPECT_EQ(store.lastErrorOf(call.call.id()), std::optional<std::string>("no sender for the client AccountService/private"));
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

  store.advance(kLease);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 10u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 10u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 5u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
}

TEST(OutboxDeliveryTest, AWorkerThatDiesLeavesItsCallsToTheRetryJobAfterTheLease)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t id = written(store, kLedger, std::nullopt).call.id();

  // Its writer committed and died before sending it: the retry job leaves it alone for the lease.
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  store.advance(kLease - milliseconds(1));
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  store.advance(milliseconds(1));

  // A run claims it and dies too: the next run waits another lease, then sends it.
  EXPECT_EQ(delivery.claimDue(store).value->size(), 1u);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 0u);
  EXPECT_TRUE(ledger.sent().empty());
  store.advance(kLease);
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), std::vector<std::int64_t>{id});
}

TEST(OutboxDeliveryTest, AnOlderCallAnotherWorkerHoldsHoldsItsKeyBack)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::int64_t first  = written(store, kLedger, "payment-1").call.id();
  const std::int64_t second = written(store, kLedger, "payment-1").call.id();
  const std::int64_t other  = written(store, kLedger, "payment-2").call.id();
  store.advance(kLease);
  store.holdElsewhere(first);

  // The key's second call doesn't pass the first, which another worker has: only the other key goes.
  EXPECT_EQ(*delivery.deliverDue(store, recordingInto(refusedCalls, refusedReasons, refusalAnswer)).value, 1u);
  EXPECT_EQ(ledger.sent(), std::vector<std::int64_t>{other});
  EXPECT_EQ(store.statusOf(second), std::optional<boxpp::OutboxStatus>(boxpp::OutboxStatus::Pending));
}

TEST(OutboxDeliveryTest, ACommitsCallsGoInOneBatch)
{
  boxpp::test::MemoryOutboxStore store;
  const boxpp::test::ScriptedSender ledger(kLedger, {boxpp::delivered()});
  const boxpp::OutboxDelivery delivery(settings(), {&ledger});
  std::vector<std::int64_t> refusedCalls;
  std::vector<std::string> refusedReasons;
  std::optional<boxpp::ServiceError> refusalAnswer;
  const std::vector<boxpp::OutboxStore::Written> calls = writtenTogether(store, kLedger, {"payment-1", "payment-1", std::nullopt});
  const boxpp::OutboxStore::Written& posting           = calls.at(0);
  const boxpp::OutboxStore::Written& event             = calls.at(1);
  const boxpp::OutboxStore::Written& balance           = calls.at(2);

  // One key's calls in the order written, and every one delivered and removed, with no transaction.
  EXPECT_EQ(delivery.deliver(store, {posting.call, event.call, balance.call}, recordingInto(refusedCalls, refusedReasons, refusalAnswer)), 3u);
  EXPECT_EQ(ledger.sent(), (std::vector<std::int64_t>{posting.call.id(), event.call.id(), balance.call.id()}));
  EXPECT_EQ(store.statusOf(posting.call.id()), std::nullopt);
  EXPECT_EQ(store.statusOf(event.call.id()), std::nullopt);
  EXPECT_EQ(store.commits(), 0u);
}

TEST(DeliveriesTest, TheDefaultVerdictComesFromTheStatus)
{
  EXPECT_EQ(boxpp::deliveryOf(200, std::nullopt).type(), boxpp::DeliveryType::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(204, std::nullopt).type(), boxpp::DeliveryType::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(207, std::nullopt).type(), boxpp::DeliveryType::Delivered);
  EXPECT_EQ(boxpp::deliveryOf(0, "connection refused").type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(0, "connection refused").reason(), std::optional<std::string>("connection refused"));
  EXPECT_EQ(boxpp::deliveryOf(500, std::nullopt).type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(503, "HTTP 503").type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(408, std::nullopt).type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(429, std::nullopt).type(), boxpp::DeliveryType::Retry);
  // The credential is applied at send time: a wrong or rotating key is retried, not refused.
  EXPECT_EQ(boxpp::deliveryOf(401, "HTTP 401: no key").type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(403, std::nullopt).type(), boxpp::DeliveryType::Retry);
  EXPECT_EQ(boxpp::deliveryOf(400, "HTTP 400: bad").type(), boxpp::DeliveryType::Refused);
  EXPECT_EQ(boxpp::deliveryOf(404, std::nullopt).type(), boxpp::DeliveryType::Refused);
  EXPECT_EQ(boxpp::deliveryOf(404, std::nullopt).reason(), std::optional<std::string>("HTTP 404"));
  EXPECT_EQ(boxpp::deliveryText(boxpp::retry("HTTP 503")), "Retry: HTTP 503");
  EXPECT_EQ(boxpp::deliveryText(boxpp::delivered()), "Delivered");
}
