#pragma once

// boxpp::Failure, made and read: the builders a service's code returns its failures with
// (`return boxpp::notFound("no note " + id);`), and how every transport answers one.
//
// A Failure (service/spec/models/Failure.yaml) is a kind, a message and an optional code. Its kind
// says how it is answered: failureStatus() is the HTTP status of each kind, which an HTTP Result
// answers when its spec declares that status (`Result::of`, `Result::failed`), a WebSocket reply
// carries as its code, and a RabbitMQ answer reads as retry (Unavailable) or error (the rest).

#include "generated/cpp/boxpp/Failure.hpp"
#include "generated/cpp/boxpp/StorageFailure.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp
{

/// A failure of this kind; the code is optional.
Failure failure(FailureKind kind, const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// The request is wrong (400).
Failure badRequest(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// What the request names doesn't exist (404).
Failure notFound(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// The state forbids it (409).
Failure conflict(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A database or a service it needs is down: worth a retry (503).
Failure unavailable(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A service it called answered wrong (502).
Failure badGateway(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A bug, or stored data its model refuses (500: boxpp's own, the message only logged).
Failure internal(const std::string& message, const std::optional<std::string>& code = std::nullopt) noexcept;

/// A storage failure as the Failure a handler answers, its fault the code ("Retryable"): Failed,
/// Retryable and Duplicate are Unavailable (the database is down, the transaction died, or another
/// request inserted the same key first: a retry finds the row), ConcurrencyViolation, Corrupt and
/// Rejected Internal (something wrote around the service, a stored row breaks its model, or the
/// database refused a statement: a bug).
Failure asFailure(const StorageFailure& failure) noexcept;

/// The HTTP status a failure of this kind answers: 400, 404, 409, 503, 502, 500.
std::uint16_t failureStatus(FailureKind kind) noexcept;

/// The failure as a log line: "NotFound [NOTE_NOT_FOUND]: no note 7".
std::string failureText(const Failure& failure) noexcept;

} // namespace boxpp
