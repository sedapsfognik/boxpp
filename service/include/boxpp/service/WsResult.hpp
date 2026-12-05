#pragma once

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
  explicit WsResult(std::shared_ptr<T> model) : model_(std::move(model)) {}

  // Error — reply with {code, message}; codes follow HTTP (400 bad request,
  // 404 not found, 500 internal error)
  static WsResult<T> makeError(std::string error, int code = 400)
  {
    WsResult<T> r;
    r.error_ = std::move(error);
    r.code_  = code;
    return r;
  }

  bool                              isError()  const { return error_.has_value(); }
  const std::optional<std::string>& getError() const { return error_; }
  int                               getCode()  const { return code_; }
  std::shared_ptr<T>                getModel() const { return model_; }

private:
  WsResult() = default;

  std::shared_ptr<T>         model_;
  std::optional<std::string> error_;
  int                        code_ = 0;
};

} // namespace boxpp
