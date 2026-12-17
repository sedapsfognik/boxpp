// boxpp/service/storage/StorageResult.hpp — what every service's storage answers: a value or a
// boxpp::StorageError (service/spec/models/StorageError.yaml), StorageResult<void> for no value,
// and how a ServiceResult is made from one (asServiceError, ServiceResult::of).

#include <optional>
#include <string>

#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageErrors.hpp>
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
  const boxpp::StorageResult<std::string> stored = boxpp::StorageResult<std::string>::ofError(boxpp::StorageErrorType::Retryable, "deadlock detected");
  EXPECT_FALSE(stored.ok());
  EXPECT_EQ(boxpp::valueOf(stored), nullptr);
  EXPECT_EQ(boxpp::errorOf(stored).type(), boxpp::StorageErrorType::Retryable);
  EXPECT_EQ(boxpp::errorOf(stored).message(), "deadlock detected");
}

TEST(StorageResultTest, NeitherValueNorErrorIsUnavailable)
{
  const boxpp::StorageResult<std::string> empty{};
  EXPECT_FALSE(empty.ok());
  EXPECT_EQ(boxpp::errorOf(empty).type(), boxpp::StorageErrorType::Unavailable);
}

TEST(StorageResultTest, EmptyWordsStillMakeAFailure)
{
  EXPECT_EQ(boxpp::storageError(boxpp::StorageErrorType::Unavailable, "").message(), "storage failure");
}

TEST(StorageResultTest, ACallWithNoValueIsDoneOrFailed)
{
  EXPECT_TRUE(boxpp::StorageResult<void>::of().ok());
  const boxpp::StorageResult<void> failed = boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Duplicate, "key taken");
  EXPECT_FALSE(failed.ok());
  EXPECT_EQ(boxpp::errorOf(failed).type(), boxpp::StorageErrorType::Duplicate);
}

TEST(StorageResultTest, EachFaultIsAnsweredAsItsFailureKind)
{
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Unavailable, "x")).type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Retryable, "x")).type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Duplicate, "x")).type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::ConcurrencyViolation, "x")).type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Corrupt, "x")).type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Rejected, "x")).type(), boxpp::ServiceErrorType::Internal);

  const boxpp::ServiceError failure = boxpp::asServiceError(boxpp::storageError(boxpp::StorageErrorType::Retryable, "deadlock detected"));
  EXPECT_EQ(failure.message(), "deadlock detected");
  EXPECT_EQ(failure.code(), std::optional<std::string>("Retryable"));
}

TEST(StorageResultTest, AServiceResultIsMadeFromWhatTheStorageAnswered)
{
  const boxpp::ServiceResult<std::string> found = boxpp::ServiceResult<std::string>::of(boxpp::StorageResult<std::string>::of("row"));
  ASSERT_TRUE(found.ok());
  EXPECT_EQ(found.value, std::optional<std::string>("row"));

  const boxpp::ServiceResult<std::string> refused =
    boxpp::ServiceResult<std::string>::of(boxpp::StorageResult<std::string>::ofError(boxpp::StorageErrorType::Corrupt, "a row breaks its model"));

  ASSERT_FALSE(refused.ok());
  ASSERT_TRUE(refused.error.has_value());
  EXPECT_EQ(refused.error->type(), boxpp::ServiceErrorType::Internal);

  EXPECT_TRUE(boxpp::ServiceResult<void>::of(boxpp::StorageResult<void>::of()).ok());

  const boxpp::ServiceResult<void> busy =
    boxpp::ServiceResult<void>::of(boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "lock timeout"));

  ASSERT_FALSE(busy.ok());
  ASSERT_TRUE(busy.error.has_value());
  EXPECT_EQ(busy.error->type(), boxpp::ServiceErrorType::Unavailable);
}

TEST(StorageResultTest, AServiceResultFailsWithWhatTheStorageFailedWith)
{
  const boxpp::StorageResult<std::string> rows = boxpp::StorageResult<std::string>::ofError(boxpp::StorageErrorType::Retryable, "deadlock detected");
  ASSERT_TRUE(rows.error.has_value());

  const boxpp::ServiceResult<bool> answered = boxpp::ServiceResult<bool>::ofError(*rows.error);
  ASSERT_FALSE(answered.ok());
  ASSERT_TRUE(answered.error.has_value());
  EXPECT_EQ(answered.error->type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(answered.error->code(), std::optional<std::string>("Retryable"));

  const boxpp::ServiceResult<void> notDone = boxpp::ServiceResult<void>::ofError(*rows.error);
  ASSERT_TRUE(notDone.error.has_value());
  EXPECT_EQ(notDone.error->type(), boxpp::ServiceErrorType::Unavailable);
}
