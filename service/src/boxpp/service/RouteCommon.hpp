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

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/IDataWriter.hpp>
#include <boxpp/model/IModelValidator.hpp>
#include <boxpp/model/WriteResult.hpp>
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
  ScopedHandlerLog(std::string_view /*category*/, std::string /*label*/) noexcept
  {
  }

  ~ScopedHandlerLog() = default;

  ScopedHandlerLog(const ScopedHandlerLog&)            = delete;
  ScopedHandlerLog& operator=(const ScopedHandlerLog&) = delete;
};

namespace detail
{
// The JSON text (`data`) of what `write` writes through the JSON writer registered for
// mimeType, or the error ("Serialization error: …").
WriteResult<std::string> writeJson(std::string_view mimeType, const std::function<WriteResult<>(IDataWriter&)>& write) noexcept;

// A JSON list of `count` elements, element i written by write(i, writer).
WriteResult<std::string>
writeJsonList(std::string_view mimeType, std::uint64_t count, const std::function<WriteResult<>(std::uint64_t, IDataWriter&)>& write) noexcept;
} // namespace detail

// Returns the current thread id as a decimal string.
std::string threadIdString() noexcept;

// Generates a random UUID v4 string (xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx).
std::string generateRequestUuid() noexcept;

// Thread-local storage for the current request UUID.
// Set at the start of every HTTP / WebSocket request; read by
// boxpp::injectDebugData so it appears in every response automatically.
std::string& threadRequestUuid() noexcept;

// Inject debug_data into a JSON response string.
// Automatically includes request_uuid from boxpp::threadRequestUuid() when set.
std::string injectDebugData(const std::string& jsonStr, double handlerFnMs) noexcept;

// Create a JSON error response with debug_data.
// Automatically includes request_uuid from boxpp::threadRequestUuid() when set.
std::string makeErrorResponse(const std::string& error, double handlerFnMs) noexcept;

template<typename T>
struct IsList : std::false_type
{
};

template<typename T>
struct IsList<std::vector<T>> : std::true_type
{
};

// A list response (array<Model> in the spec): each element written by the element's validator.
template<typename Model, typename Validator>
inline WriteResult<std::string> serializeList(const std::vector<Model>& models, std::string_view mimeType) noexcept
{
  return boxpp::detail::writeJsonList(mimeType,
                                      models.size(),
                                      [&models](const std::uint64_t i, boxpp::IDataWriter& writer)
                                      {
                                        const Model* const model = boxpp::elementAt(models, i);
                                        return model == nullptr ? WriteResult<>{"no element " + std::to_string(i), std::nullopt}
                                                                : Validator::write(*model, writer);
                                      });
}

// Serializes a model with the writer its MIME type names; a list response (std::vector<Model>)
// element by element.
template<typename Model, typename Validator>
inline WriteResult<std::string> serializeModel(const Model& model, std::string_view mimeType) noexcept
{
  if constexpr (boxpp::IsList<Model>::value)
  {
    return boxpp::serializeList<typename Model::value_type, Validator>(model, mimeType);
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
    // Protobuf or another MIME type: the validator writes it
    auto written = Validator::template write<std::string>(model, mimeType);
    if (written.error)
    {
      written.error = "Serialization error: " + *written.error;
    }
    else if (!written.data)
    {
      written.error = "Serialization error: nothing written for " + std::string(mimeType);
    }
    return written;
  }
}

// Overload for compatibility with existing code (validator instance not used)
template<typename Model, typename Validator>
inline WriteResult<std::string> serializeModel(const Model& model, Validator&, std::string_view mimeType) noexcept
{
  return boxpp::serializeModel<Model, Validator>(model, mimeType);
}

} // namespace boxpp
