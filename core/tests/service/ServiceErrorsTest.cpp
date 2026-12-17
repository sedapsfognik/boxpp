// boxpp/service/ServiceErrors.hpp and ServiceResult.hpp — boxpp::ServiceError (service/spec/models/ServiceError.yaml,
// generated in namespace boxpp), its builders, how its kind answers, and boxpp::ServiceResult<T>.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <gtest/gtest.h>

TEST(ServiceErrorsTest, EachBuilderMakesItsKind)
{
  EXPECT_EQ(boxpp::badRequest("x").type(), boxpp::ServiceErrorType::BadRequest);
  EXPECT_EQ(boxpp::notFound("x").type(), boxpp::ServiceErrorType::NotFound);
  EXPECT_EQ(boxpp::conflict("x").type(), boxpp::ServiceErrorType::Conflict);
  EXPECT_EQ(boxpp::unavailable("x").type(), boxpp::ServiceErrorType::Unavailable);
  EXPECT_EQ(boxpp::badGateway("x").type(), boxpp::ServiceErrorType::BadGateway);
  EXPECT_EQ(boxpp::internal("x").type(), boxpp::ServiceErrorType::Internal);
}

TEST(ServiceErrorsTest, AFailureCarriesItsMessageAndCode)
{
  const boxpp::ServiceError plain = boxpp::notFound("no note 7");
  EXPECT_EQ(plain.message(), "no note 7");
  EXPECT_FALSE(plain.code().has_value());
  const boxpp::ServiceError coded = boxpp::notFound("no note 7", "NOTE_NOT_FOUND");
  EXPECT_EQ(coded.code(), std::optional<std::string>("NOTE_NOT_FOUND"));
  EXPECT_EQ(boxpp::errorText(coded), "NotFound [NOTE_NOT_FOUND]: no note 7");
  EXPECT_EQ(boxpp::errorText(plain), "NotFound: no note 7");
}

TEST(ServiceErrorsTest, EachKindAnswersItsHttpStatus)
{
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::BadRequest), 400);
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::NotFound), 404);
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::Conflict), 409);
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::Unavailable), 503);
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::BadGateway), 502);
  EXPECT_EQ(boxpp::errorStatus(boxpp::ServiceErrorType::Internal), 500);
}

TEST(ServiceResultTest, AValueOrAFailure)
{
  const boxpp::ServiceResult<std::uint32_t> value = boxpp::ServiceResult<std::uint32_t>::of(7);
  EXPECT_TRUE(value.ok());
  EXPECT_EQ(value.value, std::optional<std::uint32_t>(7));
  EXPECT_FALSE(value.error.has_value());

  const boxpp::ServiceResult<std::uint32_t> failed = boxpp::ServiceResult<std::uint32_t>::ofError(boxpp::conflict("taken"));
  EXPECT_FALSE(failed.ok());
  EXPECT_FALSE(failed.value.has_value());
  ASSERT_TRUE(failed.error.has_value());
  EXPECT_EQ(failed.error->type(), boxpp::ServiceErrorType::Conflict);
}

TEST(ServiceResultTest, AModelItsValidatorRefusedIsAnInternalFailure)
{
  const boxpp::ServiceError model                      = boxpp::badRequest("x");
  const boxpp::ServiceResult<boxpp::ServiceError> made = boxpp::ServiceResult<boxpp::ServiceError>::of(boxpp::CreateResult<boxpp::ServiceError>{
    .model = std::make_shared<boxpp::ServiceError>(model),
    .error = std::nullopt,
  });

  EXPECT_TRUE(made.ok());

  const boxpp::ServiceResult<boxpp::ServiceError> refused = boxpp::ServiceResult<boxpp::ServiceError>::of(boxpp::CreateResult<boxpp::ServiceError>{
    .model = nullptr,
    .error = std::string("[message] too long"),
  });

  EXPECT_FALSE(refused.ok());
  ASSERT_TRUE(refused.error.has_value());
  EXPECT_EQ(refused.error->type(), boxpp::ServiceErrorType::Internal);
  EXPECT_EQ(refused.error->message(), "[message] too long");
}

TEST(ServiceResultTest, NothingIsDoneOrItsError)
{
  EXPECT_TRUE(boxpp::ServiceResult<void>::of().ok());
  const boxpp::ServiceResult<void> failed = boxpp::ServiceResult<void>::ofError(boxpp::unavailable("database down"));
  EXPECT_FALSE(failed.ok());
  ASSERT_TRUE(failed.error.has_value());
  EXPECT_EQ(failed.error->type(), boxpp::ServiceErrorType::Unavailable);
}
