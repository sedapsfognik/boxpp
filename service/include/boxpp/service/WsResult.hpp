#pragma once

#include <memory>
#include <optional>
#include <string>

namespace boxpp
{

/**
 * @brief Result type for WebSocket endpoint handlers, analogous to RmqResult<T>.
 *
 * On success the framework serializes getModel() and sends it back to the
 * originating WebSocket connection. On error no reply is sent.
 */
template<typename T>
class WsResult
{
public:
  // Success — reply to the sender on the same connection
  explicit WsResult(std::shared_ptr<T> model) : model_(std::move(model)) {}

  // Error — no reply is sent
  static WsResult<T> makeError(std::string error)
  {
    WsResult<T> r;
    r.error_ = std::move(error);
    return r;
  }

  bool                              isError()  const { return error_.has_value(); }
  const std::optional<std::string>& getError() const { return error_; }
  std::shared_ptr<T>                getModel() const { return model_; }

private:
  WsResult() = default;

  std::shared_ptr<T>         model_;
  std::optional<std::string> error_;
};

} // namespace boxpp
