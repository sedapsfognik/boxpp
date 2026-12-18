#pragma once

// boxpp::ServiceError, made and read: the builders a service's code returns its failures with
// (`return boxpp::notFound("no note " + id);`), and how every transport answers one.
//
// A ServiceError (service/spec/models/ServiceError.yaml) is a type, a message and an optional code. Its type
// says how it is answered: errorStatus() is the HTTP status of each type, which an HTTP Result
// answers when its spec declares that status (`Result::of`, `Result::failed`), a WebSocket reply
// carries as its code, and a RabbitMQ answer reads as retry (Unavailable) or error (the rest).

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/boxpp/StorageError.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// An error of this type; the code is optional.
ServiceError serviceError(ServiceErrorType type, const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// The request is wrong (400).
ServiceError badRequest(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// What the request names doesn't exist (404).
ServiceError notFound(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// The state forbids it (409).
ServiceError conflict(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A database or a service it needs is down: worth a retry (503).
ServiceError unavailable(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A service it called answered wrong (502).
ServiceError badGateway(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A bug, or stored data its model refuses (500: boxpp's own, the message only logged).
ServiceError internal(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A storage failure as the ServiceError a handler answers, its type the code ("Retryable"): Unavailable,
/// Retryable and Duplicate are Unavailable (the database is down, the transaction died, or another
/// request inserted the same key first: a retry finds the row), ConcurrencyViolation, Corrupt and
/// Rejected Internal (something wrote around the service, a stored row breaks its model, or the
/// database refused a statement: a bug).
ServiceError asServiceError(const StorageError& failure) noexcept;

/// The error a line answers with this HTTP status, the one the result macros write (ResultMacros.hpp):
/// 400 BadRequest, 404 NotFound, 409 Conflict, 500 Internal, 502 BadGateway, 503 Unavailable. Another
/// status is a bug (boxpp::fatal): the macros spell only these.
ServiceError statusError(std::uint16_t status, const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// The same with a service's own error code: a generated enum (its toStringStd names it) or text.
template<typename Code>
ServiceError statusError(std::uint16_t status, Code code, const std::string& message) noexcept;

/// An error code as the text an error carries: a generated enum's name.
template<typename Code>
std::string errorCodeText(Code code) noexcept;

/// The same for a code that is already text ("NOTE_NOT_FOUND").
std::string errorCodeText(const std::string& code) noexcept;

std::string errorCodeText(const char* code) noexcept;

/// The HTTP status an error of this type answers: 400, 404, 409, 503, 502, 500.
std::uint16_t errorStatus(ServiceErrorType type) noexcept;

/// The failure as a log line: "NotFound [NOTE_NOT_FOUND]: no note 7".
std::string errorText(const ServiceError& failure) noexcept;

} // namespace boxpp

#include <boxpp/service/ServiceErrors.tpp>
