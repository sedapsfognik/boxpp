#pragma once

// What the result macros (<boxpp/service/ResultMacros.hpp>) call, one overload per shape of result:
// did the call get through, why not, did it give a value, the value. Not for service code: the macros
// are the interface.
//
// A storage call that didn't get through answers 503 (its type the code, as asServiceError names it). A
// call to another of our services (its generated ServiceClientResult) that didn't get through answers by
// boxpp's contract between services (docs/proposals/ERROR_MACROS.md, 13): its 4xx, 404 included, is 500
// (we sent something it refuses: our bug, a wrong key, versions out of step; asking again won't help);
// its 5xx, no answer or a body that didn't read is 502 (a service we depend on failed). Our own
// function's failure keeps the status it chose. A call that got through gives no value when its optional
// or its array is empty: another service's `null` (json::optional) or `[]`, like a storage read.

#include "generated/cpp/boxpp/ServiceError.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/client/ServiceClientResult.hpp>
#include <boxpp/client/ServiceClientVoidResult.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/service/storage/StorageResult.hpp>

namespace boxpp::detail
{

/// The storage answered.
template<typename T>
bool gotThrough(const StorageResult<T>& result) noexcept;

/// Our own function succeeded.
template<typename T>
bool gotThrough(const ServiceResult<T>& result) noexcept;

/// A step that answers only a refusal didn't refuse.
bool gotThrough(const std::optional<ServiceError>& refusal) noexcept;

/// Another of our services answered its 2xx, with a body that read as its model.
template<typename T>
bool gotThrough(const ServiceClientResult<T>& result) noexcept;

bool gotThrough(const ServiceClientVoidResult& result) noexcept;

/// A storage call that failed: 503, the storage's message, its type the code.
template<typename T>
ServiceError unavailableFailure(const StorageResult<T>& result) noexcept;

/// A storage call that failed: 503, as unavailableFailure.
template<typename T>
ServiceError callFailure(const StorageResult<T>& result) noexcept;

/// Our own function's failure, as it chose it.
template<typename T>
ServiceError callFailure(const ServiceResult<T>& result) noexcept;

/// A step's refusal, as it chose it.
ServiceError callFailure(const std::optional<ServiceError>& refusal) noexcept;

/// A call to another of our services that failed, with the client's text ("HTTP 503: …", "no answer", a
/// body that didn't read as its model): its 4xx is 500, the rest 502.
template<typename T>
ServiceError callFailure(const ServiceClientResult<T>& result) noexcept;

ServiceError callFailure(const ServiceClientVoidResult& result) noexcept;

/// What a call to another of our services that failed answers, by its status: a 4xx (or a request the
/// client refused to send, 400) is Internal, 500; anything else (0 for no answer, a 5xx, a 2xx whose body
/// didn't read) is BadGateway, 502.
ServiceError serviceCallFailure(std::int32_t statusCode, const std::optional<std::string>& error) noexcept;

/// A value that can be missing (an optional) is there, an array has an element; any other value is.
template<typename T>
bool hasValue(const StorageResult<std::optional<T>>& result) noexcept;

template<typename T>
bool hasValue(const StorageResult<std::vector<T>>& result) noexcept;

template<typename T>
bool hasValue(const StorageResult<T>& result) noexcept;

template<typename T>
bool hasValue(const ServiceResult<std::optional<T>>& result) noexcept;

template<typename T>
bool hasValue(const ServiceResult<std::vector<T>>& result) noexcept;

template<typename T>
bool hasValue(const ServiceResult<T>& result) noexcept;

template<typename T>
bool hasValue(const ServiceClientResult<std::optional<T>>& result) noexcept;

template<typename T>
bool hasValue(const ServiceClientResult<std::vector<T>>& result) noexcept;

template<typename T>
bool hasValue(const ServiceClientResult<T>& result) noexcept;

/// What the call gave, as it gave it (an optional stays an optional). Called only after gotThrough:
/// no value then is a bug (boxpp::fatal).
template<typename T>
T valueOfCall(StorageResult<T>&& result) noexcept;

template<typename T>
T valueOfCall(ServiceResult<T>&& result) noexcept;

/// A call with no value (a write, an operation's ServiceResult<void>, a step's refusal) gives nothing.
void valueOfCall(StorageResult<void>&& result) noexcept;

void valueOfCall(ServiceResult<void>&& result) noexcept;

void valueOfCall(std::optional<ServiceError>&& refusal) noexcept;

/// Another service's answer, as its model (a copy of the client's shared one).
template<typename T>
T valueOfCall(ServiceClientResult<T>&& result) noexcept;

void valueOfCall(ServiceClientVoidResult&& result) noexcept;

/// The value inside: an optional's value, an array as it is. Called only after gotThrough and hasValue.
template<typename T>
T valueInside(StorageResult<std::optional<T>>&& result) noexcept;

template<typename T>
T valueInside(StorageResult<T>&& result) noexcept;

template<typename T>
T valueInside(ServiceResult<std::optional<T>>&& result) noexcept;

template<typename T>
T valueInside(ServiceResult<T>&& result) noexcept;

template<typename T>
T valueInside(ServiceClientResult<std::optional<T>>&& result) noexcept;

template<typename T>
T valueInside(ServiceClientResult<T>&& result) noexcept;

/// The failure of a line with no value: that status and message.
ServiceError noValue(std::uint16_t status, const std::string& message) noexcept;

/// The same with a service's own error code (a generated enum).
template<typename Code>
ServiceError noValue(std::uint16_t status, Code code, const std::string& message) noexcept;

} // namespace boxpp::detail

#include <boxpp/service/detail/ResultMacroParts.tpp>
