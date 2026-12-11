#pragma once

// What the route headers of every transport share (HttpRoutes.hpp, WsRoutes.hpp,
// RmqRoutes.hpp, TgBotRoutes.hpp, ChronRoutes.hpp): the token-pasting macros,
// the handler log scope, the request UUID and debug_data helpers, and writing a
// model as JSON. Internal: endpoint files never call any of it directly.
//
// The functions are defined once, in the service runtime (src/RouteCommon.cpp),
// so a translation unit that registers handlers does not compile a JSON library.

#include <cstdint>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include <boxpp/adapters/data_writer.hpp>
#include <boxpp/model/model_validator.hpp>
#include <boxpp/service/LogPreview.hpp>

#include <string_view>
#include <type_traits>

// Helper macros for generating unique identifiers inside other macros.
// Used to avoid ODR violations when the same handler function is bound to
// multiple routes (e.g. overloaded handlers with different body models).
#define BOXPP_CONCAT_INNER(a, b) a##b
#define BOXPP_CONCAT(a, b) BOXPP_CONCAT_INNER(a, b)

// Handler argument passers
#define BOXPP_PASS_headers headers
#define BOXPP_PASS_body body
#define BOXPP_PASS_items items
#define BOXPP_PASS_multipart multipart
#define BOXPP_PASS_query query
#define BOXPP_PASS_pathParams pathParams

// ---------------------------------------------------------------------------
// Uniform handler-invocation logging.
//
// ScopedHandlerLog brackets a single handler invocation: it logs
// "[category] label started" on construction and "[category] label finished in
// <N> ms" on destruction. The route-binding macros for every subsystem
// (HTTP / WebSocket / RabbitMQ / Telegram) wrap each handler in one of these so
// that start / end / execution-time logging is automatic and uniform — the same
// behaviour the chron scheduler already provides for jobs. Handler bodies hold
// business logic only.
// ---------------------------------------------------------------------------
namespace boxpp
{
class ScopedHandlerLog
{
public:
  ScopedHandlerLog(std::string_view /*category*/, std::string /*label*/)
  {
  }

  ~ScopedHandlerLog() = default;

  ScopedHandlerLog(const ScopedHandlerLog&)            = delete;
  ScopedHandlerLog& operator=(const ScopedHandlerLog&) = delete;
};

namespace detail
{
// The JSON text of what `write` writes through the JSON writer registered for
// mimeType. A write error throws std::runtime_error("Serialization error: …").
std::string writeJson(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write);

// A JSON list of `count` elements, element i written by write(i, writer).
std::string writeJsonList(std::string_view mimeType, std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, IDataWriter&)>& write);
} // namespace detail
} // namespace boxpp

// Returns the current thread id as a decimal string.
std::string boxpp_thread_id_str();

// Generates a random UUID v4 string (xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx).
std::string boxpp_generate_request_uuid();

// Thread-local storage for the current request UUID.
// Set at the start of every HTTP / WebSocket request; read by
// boxpp_inject_debug_data so it appears in every response automatically.
std::string& boxpp_thread_request_uuid();

// Inject debug_data into a JSON response string.
// Automatically includes request_uuid from boxpp_thread_request_uuid() when set.
std::string boxpp_inject_debug_data(const std::string& jsonStr, double handler_fn_ms);

// Create a JSON error response with debug_data.
// Automatically includes request_uuid from boxpp_thread_request_uuid() when set.
std::string boxpp_make_error_response(const std::string& error, double handler_fn_ms);

template<typename T>
struct boxpp_is_list : std::false_type
{
};

template<typename T>
struct boxpp_is_list<std::vector<T>> : std::true_type
{
};

// A list response (array<Model> in the spec): each element written by the element's validator.
template<typename Model, typename Validator>
inline std::string boxpp_serialize_list(const std::vector<Model>& models, std::string_view mimeType)
{
  return boxpp::detail::writeJsonList(mimeType,
                                      models.size(),
                                      [&models](const std::uint64_t i, boxpp::IDataWriter& writer)
                                      {
                                        return Validator::write(models[i], writer);
                                      });
}

// Serializes a model with the writer its MIME type names; a list response (std::vector<Model>)
// element by element.
template<typename Model, typename Validator>
inline std::string boxpp_serialize_model(const Model& model, std::string_view mimeType)
{
  if constexpr (boxpp_is_list<Model>::value)
  {
    return boxpp_serialize_list<typename Model::value_type, Validator>(model, mimeType);
  }
  else
  {
    if (mimeType == "application/json")
    {
      return boxpp::detail::writeJson(mimeType,
                                      [&model](boxpp::IDataWriter& writer)
                                      {
                                        return Validator::write(model, writer);
                                      });
    }
    // Fallback for protobuf or other MIME types
    const auto writeResult = Validator::template write<std::string>(model, mimeType);
    if (writeResult.error)
    {
      throw std::runtime_error("Serialization error: " + *writeResult.error);
    }
    return *writeResult.data;
  }
}

// Overload for compatibility with existing code (validator instance not used)
template<typename Model, typename Validator>
inline std::string boxpp_serialize_model(const Model& model, Validator&, std::string_view mimeType)
{
  return boxpp_serialize_model<Model, Validator>(model, mimeType);
}
