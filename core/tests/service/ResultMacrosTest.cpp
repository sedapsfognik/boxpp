// boxpp/service/ResultMacros.hpp — one line per call that may fail: TRY, OR_<status> and
// RETURN_<status>_IF, over storage results, our own operations' results and a step's refusal.

#include "enums/StorageErrorTypeConversions.hpp"
#include "generated/cpp/boxpp/ServiceError.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResult.hpp>
#include <gtest/gtest.h>

namespace
{

boxpp::StorageResult<std::vector<std::int64_t>> getRows(const bool up) noexcept
{
  return up ? boxpp::StorageResult<std::vector<std::int64_t>>::of({1, 2})
            : boxpp::StorageResult<std::vector<std::int64_t>>::ofError(boxpp::StorageErrorType::Retryable, "deadlock");
}

boxpp::StorageResult<std::vector<std::int64_t>> getList(const bool up, const bool filled) noexcept
{
  if (!up)
  {
    return boxpp::StorageResult<std::vector<std::int64_t>>::ofError(boxpp::StorageErrorType::Unavailable, "not connected");
  }

  return boxpp::StorageResult<std::vector<std::int64_t>>::of(filled ? std::vector<std::int64_t>{3, 4, 5} : std::vector<std::int64_t>{});
}

boxpp::ServiceResult<std::vector<std::int64_t>> getOwnList(const bool succeeds, const bool filled) noexcept
{
  if (!succeeds)
  {
    return boxpp::ServiceResult<std::vector<std::int64_t>>::ofError(boxpp::conflict("already finished"));
  }

  return boxpp::ServiceResult<std::vector<std::int64_t>>::of(filled ? std::vector<std::int64_t>{3, 4, 5} : std::vector<std::int64_t>{});
}

boxpp::StorageResult<std::optional<std::int64_t>> getRow(const bool up, const bool found) noexcept
{
  if (!up)
  {
    return boxpp::StorageResult<std::optional<std::int64_t>>::ofError(boxpp::StorageErrorType::Unavailable, "not connected");
  }

  return boxpp::StorageResult<std::optional<std::int64_t>>::of(found ? std::optional<std::int64_t>(7) : std::nullopt);
}

boxpp::StorageResult<void> lockRows(const bool up) noexcept
{
  return up ? boxpp::StorageResult<void>::of() : boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "lock timeout");
}

boxpp::ServiceResult<std::int64_t> getOwn(const bool succeeds) noexcept
{
  return succeeds ? boxpp::ServiceResult<std::int64_t>::of(5) : boxpp::ServiceResult<std::int64_t>::ofError(boxpp::conflict("already finished"));
}

std::optional<boxpp::ServiceError> getRefusal(const bool refuses) noexcept
{
  return refuses ? std::optional<boxpp::ServiceError>(boxpp::badRequest("refused")) : std::nullopt;
}

boxpp::ServiceResult<std::uint64_t> countRows(const bool up) noexcept
{
  const auto rows = TRY(getRows(up));
  return boxpp::ServiceResult<std::uint64_t>::of(rows.size());
}

boxpp::ServiceResult<bool> readOptional(const bool up, const bool found) noexcept
{
  const auto row = TRY(getRow(up, found));
  return boxpp::ServiceResult<bool>::of(row.has_value());
}

boxpp::ServiceResult<std::int64_t> findRow(const bool up, const bool found) noexcept
{
  const auto row = OR_404(getRow(up, found), "no row 7");
  return boxpp::ServiceResult<std::int64_t>::of(row);
}

boxpp::ServiceResult<std::int64_t> findRowWithCode(const bool found) noexcept
{
  const auto row = OR_500(getRow(true, found), boxpp::StorageErrorType::Corrupt, "row 7 must exist");
  return boxpp::ServiceResult<std::int64_t>::of(row);
}

boxpp::ServiceResult<std::uint64_t> countList(const bool up, const bool filled) noexcept
{
  const auto list = OR_500(getList(up, filled), "the list must have an element");
  return boxpp::ServiceResult<std::uint64_t>::of(list.size());
}

boxpp::ServiceResult<std::uint64_t> countOwnList(const bool succeeds, const bool filled) noexcept
{
  const auto ownList = OR_404(getOwnList(succeeds, filled), "nothing listed");
  return boxpp::ServiceResult<std::uint64_t>::of(ownList.size());
}

boxpp::ServiceResult<std::uint64_t> countListAsItIs(const bool filled) noexcept
{
  const auto list = TRY(getList(true, filled));
  return boxpp::ServiceResult<std::uint64_t>::of(list.size());
}

boxpp::ServiceResult<std::int64_t> passOwn(const bool succeeds) noexcept
{
  const auto own = TRY(getOwn(succeeds));
  return boxpp::ServiceResult<std::int64_t>::of(own + 1);
}

boxpp::ServiceResult<void> lockThenGo(const bool up) noexcept
{
  TRY(lockRows(up));
  return boxpp::ServiceResult<void>::of();
}

boxpp::ServiceResult<void> stepThenGo(const bool refuses) noexcept
{
  TRY(getRefusal(refuses));
  return boxpp::ServiceResult<void>::of();
}

boxpp::ServiceResult<void> finishOwn(const bool succeeds) noexcept
{
  return succeeds ? boxpp::ServiceResult<void>::of() : boxpp::ServiceResult<void>::ofError(boxpp::badGateway("the provider refused"));
}

boxpp::ServiceResult<std::int64_t> finishThenGo(const bool succeeds) noexcept
{
  TRY(finishOwn(succeeds));
  return boxpp::ServiceResult<std::int64_t>::of(1);
}

std::optional<boxpp::ServiceError> refuseWhen(const bool cond) noexcept
{
  RETURN_400_IF(cond, "the request breaks a rule");
  return std::nullopt;
}

boxpp::ServiceResult<void> refuseWithCode(const bool cond) noexcept
{
  RETURN_409_IF(cond, boxpp::StorageErrorType::Duplicate, "already there");
  return boxpp::ServiceResult<void>::of();
}

std::string describe(std::int32_t& calls) noexcept
{
  ++calls;
  return "described";
}

boxpp::ServiceResult<std::int64_t> findCountingMessages(const bool found, std::int32_t& calls) noexcept
{
  const auto row = OR_404(getRow(true, found), describe(calls));
  return boxpp::ServiceResult<std::int64_t>::of(row);
}

} // namespace

TEST(ResultMacrosTest, TryGivesTheValueOrAnswers503WithTheStoragesWords)
{
  EXPECT_EQ(*countRows(true).value, 2U);
  const boxpp::ServiceResult<std::uint64_t> failed = countRows(false);
  ASSERT_TRUE(failed.error.has_value());
  EXPECT_EQ(failed.error->type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(failed.error->message(), "deadlock");
  EXPECT_EQ(failed.error->code(), std::optional<std::string>("Retryable"));
}

TEST(ResultMacrosTest, TryKeepsAnOptionalAsItIs)
{
  EXPECT_TRUE(*readOptional(true, true).value);
  EXPECT_FALSE(*readOptional(true, false).value);
  EXPECT_EQ(readOptional(false, true).error->type(), boxpp::ServiceErrorType::Unavailable);
}

TEST(ResultMacrosTest, OrStatusAnswers503WhenTheReadFailsAndItsStatusWhenNothingIsThere)
{
  EXPECT_EQ(*findRow(true, true).value, 7);
  EXPECT_EQ(findRow(false, true).error->type(), boxpp::ServiceErrorType::Unavailable);
  const boxpp::ServiceResult<std::int64_t> missing = findRow(true, false);
  EXPECT_EQ(missing.error->type(), boxpp::ServiceErrorType::NotFound);
  EXPECT_EQ(missing.error->message(), "no row 7");
}

TEST(ResultMacrosTest, OrStatusCarriesAServicesErrorCode)
{
  const boxpp::ServiceResult<std::int64_t> missing = findRowWithCode(false);
  EXPECT_EQ(missing.error->type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(missing.error->code(), std::optional<std::string>("Corrupt"));
  EXPECT_EQ(*findRowWithCode(true).value, 7);
}

TEST(ResultMacrosTest, OrStatusAnswersItsStatusForAnEmptyStorageArray)
{
  EXPECT_EQ(*countList(true, true).value, 3U);
  EXPECT_EQ(countList(false, true).error->type(), boxpp::ServiceErrorType::Unavailable);
  const boxpp::ServiceResult<std::uint64_t> empty = countList(true, false);
  EXPECT_EQ(empty.error->type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(empty.error->message(), "the list must have an element");
}

TEST(ResultMacrosTest, OrStatusAnswersItsStatusForAnEmptyArrayOfOurOwn)
{
  EXPECT_EQ(*countOwnList(true, true).value, 3U);
  EXPECT_EQ(countOwnList(false, true).error->type(), boxpp::ServiceErrorType::Conflict);
  EXPECT_EQ(countOwnList(true, false).error->type(), boxpp::ServiceErrorType::NotFound);
}

TEST(ResultMacrosTest, TryKeepsAnEmptyArrayAsItIs)
{
  EXPECT_EQ(*countListAsItIs(true).value, 3U);
  EXPECT_EQ(*countListAsItIs(false).value, 0U);
}

TEST(ResultMacrosTest, TryPassesOurOwnFailureOnAsItChoseIt)
{
  EXPECT_EQ(*passOwn(true).value, 6);
  EXPECT_EQ(passOwn(false).error->type(), boxpp::ServiceErrorType::Conflict);
}

TEST(ResultMacrosTest, TryOnAStorageWriteThatFailedAnswers503)
{
  EXPECT_TRUE(lockThenGo(true).ok());
  EXPECT_EQ(lockThenGo(false).error->type(), boxpp::ServiceErrorType::Unavailable);
}

TEST(ResultMacrosTest, TryPassesAStepsRefusalOn)
{
  EXPECT_TRUE(stepThenGo(false).ok());
  EXPECT_EQ(stepThenGo(true).error->type(), boxpp::ServiceErrorType::BadRequest);
}

TEST(ResultMacrosTest, TryOnOurOwnOperationWithNoValuePassesItsFailureOn)
{
  EXPECT_EQ(*finishThenGo(true).value, 1);
  EXPECT_EQ(finishThenGo(false).error->type(), boxpp::ServiceErrorType::BadGateway);
}

TEST(ResultMacrosTest, ARefusalAnswersItsStatusAsTheFunctionsResult)
{
  EXPECT_FALSE(refuseWhen(false).has_value());
  EXPECT_EQ(refuseWhen(true)->type(), boxpp::ServiceErrorType::BadRequest);
  EXPECT_EQ(refuseWithCode(true).error->code(), std::optional<std::string>("Duplicate"));
  EXPECT_TRUE(refuseWithCode(false).ok());
}

TEST(ResultMacrosTest, TheMessageIsBuiltOnlyOnFailure)
{
  std::int32_t calls = 0;
  EXPECT_TRUE(findCountingMessages(true, calls).ok());
  EXPECT_EQ(calls, 0);
  EXPECT_FALSE(findCountingMessages(false, calls).ok());
  EXPECT_EQ(calls, 1);
}

TEST(ResultMacrosTest, EachStatusMakesItsKind)
{
  EXPECT_EQ(boxpp::statusError(400, "x").type(), boxpp::ServiceErrorType::BadRequest);
  EXPECT_EQ(boxpp::statusError(404, "x").type(), boxpp::ServiceErrorType::NotFound);
  EXPECT_EQ(boxpp::statusError(409, "x").type(), boxpp::ServiceErrorType::Conflict);
  EXPECT_EQ(boxpp::statusError(500, "x").type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(boxpp::statusError(502, "x").type(), boxpp::ServiceErrorType::BadGateway);
  EXPECT_EQ(boxpp::statusError(503, "x").type(), boxpp::ServiceErrorType::Unavailable);
}
