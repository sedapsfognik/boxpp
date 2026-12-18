#include "enums/ServiceErrorTypeConversions.hpp"
#include "enums/StorageErrorTypeConversions.hpp"
#include "generated/cpp/boxpp/ServiceErrorValidator.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>
#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/ServiceErrors.hpp>

namespace boxpp
{

ServiceError serviceError(const ServiceErrorType type, const std::string& message, const std::optional<std::string>& code) noexcept
{
  const CreateResult<ServiceError> made = ServiceErrorValidator::create({
    .type    = type,
    .code    = code,
    .message = message,
  });

  if (!made.model)
  {
    // ServiceError's fields have no constraints: every type, message and code is valid.
    fatal("boxpp::failure: ServiceError refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

ServiceError badRequest(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::BadRequest, message, code);
}

ServiceError notFound(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::NotFound, message, code);
}

ServiceError conflict(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::Conflict, message, code);
}

ServiceError unavailable(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::Unavailable, message, code);
}

ServiceError badGateway(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::BadGateway, message, code);
}

ServiceError internal(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return serviceError(ServiceErrorType::Internal, message, code);
}

ServiceError statusError(const std::uint16_t status, const std::string& message, const std::optional<std::string>& code) noexcept
{
  switch (status)
  {
    case 400:
      return badRequest(message, code);
    case 404:
      return notFound(message, code);
    case 409:
      return conflict(message, code);
    case 500:
      return internal(message, code);
    case 502:
      return badGateway(message, code);
    case 503:
      return unavailable(message, code);
    default:
      fatal("boxpp::statusError: no error answers status " + std::to_string(status));
  }

  return internal(message, code);
}

std::string errorCodeText(const std::string& code) noexcept
{
  return code;
}

std::string errorCodeText(const char* const code) noexcept
{
  return code;
}

ServiceError asServiceError(const StorageError& storageError) noexcept
{
  const std::string code = toStringStd(storageError.type());
  switch (storageError.type())
  {
    case StorageErrorType::Unavailable:
    case StorageErrorType::Retryable:
    case StorageErrorType::Duplicate:
      return unavailable(storageError.message(), code);
    case StorageErrorType::ConcurrencyViolation:
    case StorageErrorType::Corrupt:
    case StorageErrorType::Rejected:
      return internal(storageError.message(), code);
  }

  return internal(storageError.message(), code);
}

std::uint16_t errorStatus(const ServiceErrorType type) noexcept
{
  switch (type)
  {
    case ServiceErrorType::BadRequest:
      return 400;
    case ServiceErrorType::NotFound:
      return 404;
    case ServiceErrorType::Conflict:
      return 409;
    case ServiceErrorType::Unavailable:
      return 503;
    case ServiceErrorType::BadGateway:
      return 502;
    case ServiceErrorType::Internal:
      return 500;
  }

  return 500;
}

std::string errorText(const ServiceError& failure) noexcept
{
  const std::string type = toStringStd(failure.type());
  const std::string code = failure.code() ? " [" + *failure.code() + "]" : std::string();
  return type + code + ": " + failure.message();
}

} // namespace boxpp
