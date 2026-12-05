#pragma once

#include <memory>
#include <optional>
#include <string>

#include <pistache/http.h>

namespace boxpp
{

// Forward declaration
template<typename ModelT>
struct CreateResult;

template<typename T>
class HttpResult
{
public:
  // Constructor for successful response with model (shared_ptr)
  HttpResult(Pistache::Http::Code code, std::shared_ptr<T> model) : httpCode_(code), model_(std::move(model))
  {
  }

  // Constructor for error response
  HttpResult(Pistache::Http::Code code, std::string error) : httpCode_(code), error_(std::move(error))
  {
  }

  // Constructor from validator CreateResult struct.
  // Returns Ok on success, Internal_Server_Error on validation error.
  HttpResult(boxpp::CreateResult<T> createResult)
    : httpCode_(createResult.error ? Pistache::Http::Code::Internal_Server_Error : Pistache::Http::Code::Ok)
    , model_(std::move(createResult.model))
    , error_(std::move(createResult.error))
  {
  }

  // Delete default constructor
  HttpResult() = delete;

  // Delete copy constructor and assignment
  HttpResult(const HttpResult&)            = delete;
  HttpResult& operator=(const HttpResult&) = delete;

  // Delete move constructor and assignment
  HttpResult(HttpResult&&)            = delete;
  HttpResult& operator=(HttpResult&&) = delete;

  // Check if this is an error response
  bool isError() const
  {
    return error_.has_value();
  }

  // Get the HTTP status code
  Pistache::Http::Code getHttpCode() const
  {
    return httpCode_;
  }

  // Get the response model (only valid if not an error)
  const std::shared_ptr<T>& getModel() const
  {
    return model_;
  }

  // Get the error message (only valid if it's an error)
  const std::optional<std::string>& getError() const
  {
    return error_;
  }

private:
  Pistache::Http::Code httpCode_;
  std::shared_ptr<T> model_;
  std::optional<std::string> error_;
};

} // namespace boxpp
