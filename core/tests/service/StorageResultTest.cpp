// boxpp/service/storage/StorageResult.hpp — what every service's storage answers: a value or a
// boxpp::StorageFailure (service/spec/models/StorageFailure.yaml), StorageResult<void> for no value,
// and how a ServiceResult is made from one (asFailure, ServiceResult::of).

#include <optional>
#include <string>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <gtest/gtest.h>

TEST(StorageResultTest, AValueIsOk)
{
  const boxpp::StorageResult<std::string> stored = boxpp::StorageResult<std::string>::of("row");
  EXPECT_TRUE(stored.ok());
  ASSERT_NE(boxpp::valueOf(stored), nullptr);
  EXPECT_EQ(*boxpp::valueOf(stored), "row");
}

TEST(StorageResultTest, AFailureCarriesItsFaultAndMessage)
{
  const boxpp::StorageResult<std::string> stored = boxpp::StorageResult<std::string>::fail(boxpp::StorageFault::Retryable, "deadlock detected");
  EXPECT_FALSE(stored.ok());
  EXPECT_EQ(boxpp::valueOf(stored), nullptr);
  EXPECT_EQ(boxpp::failureOf(stored).fault(), boxpp::StorageFault::Retryable);
  EXPECT_EQ(boxpp::failureOf(stored).message(), "deadlock detected");
}

TEST(StorageResultTest, NeitherValueNorFailureIsFailed)
{
  const boxpp::StorageResult<std::string> empty{};
  EXPECT_FALSE(empty.ok());
  EXPECT_EQ(boxpp::failureOf(empty).fault(), boxpp::StorageFault::Failed);
}

TEST(StorageResultTest, EmptyWordsStillMakeAFailure)
{
  EXPECT_EQ(boxpp::storageFailure(boxpp::StorageFault::Failed, "").message(), "storage failure");
}

TEST(StorageResultTest, ACallWithNoValueIsDoneOrFailed)
{
  EXPECT_TRUE(boxpp::StorageResult<void>::of().ok());
  const boxpp::StorageResult<void> failed = boxpp::StorageResult<void>::fail(boxpp::StorageFault::Duplicate, "key taken");
  EXPECT_FALSE(failed.ok());
  EXPECT_EQ(boxpp::failureOf(failed).fault(), boxpp::StorageFault::Duplicate);
}

TEST(StorageResultTest, EachFaultIsAnsweredAsItsFailureKind)
{
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Failed, "x")).kind(), boxpp::FailureKind::Unavailable);
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Retryable, "x")).kind(), boxpp::FailureKind::Unavailable);
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Duplicate, "x")).kind(), boxpp::FailureKind::Unavailable);
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::ConcurrencyViolation, "x")).kind(), boxpp::FailureKind::Internal);
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Corrupt, "x")).kind(), boxpp::FailureKind::Internal);
  EXPECT_EQ(boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Rejected, "x")).kind(), boxpp::FailureKind::Internal);

  const boxpp::Failure failure = boxpp::asFailure(boxpp::storageFailure(boxpp::StorageFault::Retryable, "deadlock detected"));
  EXPECT_EQ(failure.message(), "deadlock detected");
  EXPECT_EQ(failure.code(), std::optional<std::string>("Retryable"));
}

TEST(StorageResultTest, AServiceResultIsMadeFromWhatTheStorageAnswered)
{
  const boxpp::ServiceResult<std::string> found = boxpp::ServiceResult<std::string>::of(boxpp::StorageResult<std::string>::of("row"));
  ASSERT_TRUE(found.ok());
  EXPECT_EQ(found.value, std::optional<std::string>("row"));

  const boxpp::ServiceResult<std::string> refused =
    boxpp::ServiceResult<std::string>::of(boxpp::StorageResult<std::string>::fail(boxpp::StorageFault::Corrupt, "a row breaks its model"));
  ASSERT_FALSE(refused.ok());
  ASSERT_TRUE(refused.failure.has_value());
  EXPECT_EQ(refused.failure->kind(), boxpp::FailureKind::Internal);

  EXPECT_TRUE(boxpp::ServiceResult<void>::of(boxpp::StorageResult<void>::of()).ok());
  const boxpp::ServiceResult<void> busy = boxpp::ServiceResult<void>::of(boxpp::StorageResult<void>::fail(boxpp::StorageFault::Failed, "lock timeout"));
  ASSERT_FALSE(busy.ok());
  ASSERT_TRUE(busy.failure.has_value());
  EXPECT_EQ(busy.failure->kind(), boxpp::FailureKind::Unavailable);
}

TEST(StorageResultTest, AServiceResultFailsWithWhatTheStorageFailedWith)
{
  const boxpp::StorageResult<std::string> rows = boxpp::StorageResult<std::string>::fail(boxpp::StorageFault::Retryable, "deadlock detected");
  ASSERT_TRUE(rows.failure.has_value());

  const boxpp::ServiceResult<bool> answered = boxpp::ServiceResult<bool>::fail(*rows.failure);
  ASSERT_FALSE(answered.ok());
  ASSERT_TRUE(answered.failure.has_value());
  EXPECT_EQ(answered.failure->kind(), boxpp::FailureKind::Unavailable);
  EXPECT_EQ(answered.failure->code(), std::optional<std::string>("Retryable"));

  const boxpp::ServiceResult<void> notDone = boxpp::ServiceResult<void>::fail(*rows.failure);
  ASSERT_TRUE(notDone.failure.has_value());
  EXPECT_EQ(notDone.failure->kind(), boxpp::FailureKind::Unavailable);
}
