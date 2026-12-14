#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/**
 * @brief What a WebSocket message handler (BOXPP_WS) returns, analogous to RmqResult<T>.
 *
 * Success: boxpp serializes getModel() and replies on the same connection with the message's
 * type_id and id. Error: it replies with {"error": {"code", "message"}} instead (WsEnvelope.hpp).
 */
template<typename T>
class WsResult
{
public:
  /// Success: reply with the model.
  explicit WsResult(std::shared_ptr<T> model) noexcept;

  /// Error: reply with {code, message}; codes follow HTTP (400 bad request, 404 not found,
  /// 500 internal error).
  static WsResult<T> makeError(std::string error, std::int32_t code = 400) noexcept;

  bool isError() const noexcept;

  const std::optional<std::string>& getError() const noexcept;

  std::int32_t getCode() const noexcept;

  std::shared_ptr<T> getModel() const noexcept;

private:
  WsResult(std::string error, std::int32_t code) noexcept;

  std::shared_ptr<T> model_;
  std::optional<std::string> error_;
  std::int32_t code_ = 0;
};

} // namespace boxpp

#include <boxpp/service/ws/WsResult.tpp>
