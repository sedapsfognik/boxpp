// boxpp/service/Failures.hpp and ServiceResult.hpp — boxpp::Failure (service/spec/models/Failure.yaml,
// generated in namespace boxpp), its builders, how its kind answers, and boxpp::ServiceResult<T>.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/Failures.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <gtest/gtest.h>

TEST(FailuresTest, EachBuilderMakesItsKind)
{
  EXPECT_EQ(boxpp::badRequest("x").kind(), boxpp::FailureKind::BadRequest);
  EXPECT_EQ(boxpp::notFound("x").kind(), boxpp::FailureKind::NotFound);
  EXPECT_EQ(boxpp::conflict("x").kind(), boxpp::FailureKind::Conflict);
  EXPECT_EQ(boxpp::unavailable("x").kind(), boxpp::FailureKind::Unavailable);
  EXPECT_EQ(boxpp::badGateway("x").kind(), boxpp::FailureKind::BadGateway);
  EXPECT_EQ(boxpp::internal("x").kind(), boxpp::FailureKind::Internal);
}

TEST(FailuresTest, AFailureCarriesItsMessageAndCode)
{
  const boxpp::Failure plain = boxpp::notFound("no note 7");
  EXPECT_EQ(plain.message(), "no note 7");
  EXPECT_FALSE(plain.code().has_value());
  const boxpp::Failure coded = boxpp::notFound("no note 7", "NOTE_NOT_FOUND");
  EXPECT_EQ(coded.code(), std::optional<std::string>("NOTE_NOT_FOUND"));
  EXPECT_EQ(boxpp::failureText(coded), "NotFound [NOTE_NOT_FOUND]: no note 7");
  EXPECT_EQ(boxpp::failureText(plain), "NotFound: no note 7");
}

TEST(FailuresTest, EachKindAnswersItsHttpStatus)
{
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::BadRequest), 400);
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::NotFound), 404);
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::Conflict), 409);
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::Unavailable), 503);
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::BadGateway), 502);
  EXPECT_EQ(boxpp::failureStatus(boxpp::FailureKind::Internal), 500);
}

TEST(ServiceResultTest, AValueOrAFailure)
{
  const boxpp::ServiceResult<std::uint32_t> value = boxpp::ServiceResult<std::uint32_t>::of(7);
  EXPECT_TRUE(value.ok());
  EXPECT_EQ(value.value, std::optional<std::uint32_t>(7));
  EXPECT_FALSE(value.failure.has_value());

  const boxpp::ServiceResult<std::uint32_t> failed = boxpp::ServiceResult<std::uint32_t>::fail(boxpp::conflict("taken"));
  EXPECT_FALSE(failed.ok());
  EXPECT_FALSE(failed.value.has_value());
  ASSERT_TRUE(failed.failure.has_value());
  EXPECT_EQ(failed.failure->kind(), boxpp::FailureKind::Conflict);
}

TEST(ServiceResultTest, AModelItsValidatorRefusedIsAnInternalFailure)
{
  const boxpp::Failure model                      = boxpp::badRequest("x");
  const boxpp::ServiceResult<boxpp::Failure> made = boxpp::ServiceResult<boxpp::Failure>::of(boxpp::CreateResult<boxpp::Failure>{
    .model = std::make_shared<boxpp::Failure>(model),
    .error = std::nullopt,
  });
  EXPECT_TRUE(made.ok());

  const boxpp::ServiceResult<boxpp::Failure> refused = boxpp::ServiceResult<boxpp::Failure>::of(boxpp::CreateResult<boxpp::Failure>{
    .model = nullptr,
    .error = std::string("[message] too long"),
  });
  EXPECT_FALSE(refused.ok());
  ASSERT_TRUE(refused.failure.has_value());
  EXPECT_EQ(refused.failure->kind(), boxpp::FailureKind::Internal);
  EXPECT_EQ(refused.failure->message(), "[message] too long");
}

TEST(ServiceResultTest, NothingIsDoneOrItsFailure)
{
  EXPECT_TRUE(boxpp::ServiceResult<void>::of().ok());
  const boxpp::ServiceResult<void> failed = boxpp::ServiceResult<void>::fail(boxpp::unavailable("database down"));
  EXPECT_FALSE(failed.ok());
  ASSERT_TRUE(failed.failure.has_value());
  EXPECT_EQ(failed.failure->kind(), boxpp::FailureKind::Unavailable);
}
