#include "enums/FailureKindConversions.hpp"
#include "enums/StorageFaultConversions.hpp"
#include "generated/cpp/boxpp/FailureValidator.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>
#include <boxpp/model/CreateResult.hpp>
#include <boxpp/service/Failures.hpp>

namespace boxpp
{

Failure failure(const FailureKind kind, const std::string& message, const std::optional<std::string>& code) noexcept
{
  const CreateResult<Failure> made = FailureValidator::create(Failure::Fields{
    .kind    = kind,
    .code    = code,
    .message = message,
  });
  if (!made.model)
  {
    // Failure's fields have no constraints: every kind, message and code is valid.
    fatal("boxpp::failure: Failure refused: " + made.error.value_or("no model"));
  }

  return *made.model;
}

Failure badRequest(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::BadRequest, message, code);
}

Failure notFound(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::NotFound, message, code);
}

Failure conflict(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::Conflict, message, code);
}

Failure unavailable(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::Unavailable, message, code);
}

Failure badGateway(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::BadGateway, message, code);
}

Failure internal(const std::string& message, const std::optional<std::string>& code) noexcept
{
  return failure(FailureKind::Internal, message, code);
}

Failure asFailure(const StorageFailure& storageFailure) noexcept
{
  const std::string code = toStringStd(storageFailure.fault());
  switch (storageFailure.fault())
  {
    case StorageFault::Failed:
    case StorageFault::Retryable:
      return unavailable(storageFailure.message(), code);
    case StorageFault::Duplicate:
      return conflict(storageFailure.message(), code);
    case StorageFault::ConcurrencyViolation:
    case StorageFault::Corrupt:
    case StorageFault::Rejected:
      return internal(storageFailure.message(), code);
  }

  return internal(storageFailure.message(), code);
}

std::uint16_t failureStatus(const FailureKind kind) noexcept
{
  switch (kind)
  {
    case FailureKind::BadRequest:
      return 400;
    case FailureKind::NotFound:
      return 404;
    case FailureKind::Conflict:
      return 409;
    case FailureKind::Unavailable:
      return 503;
    case FailureKind::BadGateway:
      return 502;
    case FailureKind::Internal:
      return 500;
  }

  return 500;
}

std::string failureText(const Failure& failure) noexcept
{
  const std::string kind = toStringStd(failure.kind());
  const std::string code = failure.code() ? " [" + *failure.code() + "]" : std::string();
  return kind + code + ": " + failure.message();
}

} // namespace boxpp
