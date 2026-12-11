#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/**
 * @brief Result type for WebSocket message handlers, analogous to RmqResult<T>.
 *
 * Success: the framework serializes getModel() and replies on the same
 * connection with the message's type_id and id. Error: it replies with
 * {"error": {"code", "message"}} instead (WsEnvelope.hpp).
 */
template<typename T>
class WsResult
{
public:
  // Success — reply with the model
  explicit WsResult(std::shared_ptr<T> model) noexcept : model_(std::move(model))
  {
  }

  // Error — reply with {code, message}; codes follow HTTP (400 bad request,
  // 404 not found, 500 internal error)
  static WsResult<T> makeError(std::string error, std::int32_t code = 400) noexcept
  {
    return WsResult<T>(std::move(error), code);
  }

  bool isError() const noexcept
  {
    return error_.has_value();
  }

  const std::optional<std::string>& getError() const noexcept
  {
    return error_;
  }

  std::int32_t getCode() const noexcept
  {
    return code_;
  }

  std::shared_ptr<T> getModel() const noexcept
  {
    return model_;
  }

private:
  WsResult() = default;

  WsResult(std::string error, std::int32_t code) noexcept : error_(std::move(error)), code_(code)
  {
  }

  std::shared_ptr<T> model_;
  std::optional<std::string> error_;
  std::int32_t code_ = 0;
};

} // namespace boxpp
