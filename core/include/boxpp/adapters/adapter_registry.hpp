#pragma once

#include "data_reader.hpp"
#include "data_writer.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>

#include <string_view>
#include <type_traits>

// Only named here: a reader or writer for a protobuf message is created where the
// message's own (generated) header is included.
namespace google::protobuf
{
class Message;
} // namespace google::protobuf

namespace boxpp
{

// One address per JSON type: what an erased JSON writer checks its output against (it works
// with a type only forward-declared, unlike typeid).
template<typename JsonType>
inline constexpr char kJsonTypeTag = 0;

// Registry for auto-registering data adapters (defined in adapter_registry.cpp).
class AdapterRegistry
{
public:
  // Factory function types
  using StringReaderFactory   = std::function<std::unique_ptr<IDataReader>(const std::string&)>;
  using ProtobufReaderFactory = std::function<std::unique_ptr<IDataReader>(const google::protobuf::Message&)>;

  // Unified writer factory - all writers now accept an output reference
  template<typename T>
  using WriterFactory = std::function<std::unique_ptr<IDataWriter>(T&)>;

  static AdapterRegistry& instance() noexcept;

  // Register factories (used by adapters during static initialization). A MIME
  // type registered twice is a programming error at static initialisation:
  // boxpp::fatal() aborts.
  void registerStringReader(std::string_view mimeType, StringReaderFactory factory) noexcept;

  void registerProtobufReader(std::string_view mimeType, ProtobufReaderFactory factory) noexcept;

  // Register JSON writer (writes to nlohmann::json or rapidjson::Document)
  template<typename JsonType>
  void registerJsonWriter(std::string_view mimeType, WriterFactory<JsonType> factory) noexcept
  {
    // Type-erase the factory to store in a single map
    registerErasedJsonWriter(mimeType,
                             [factory = std::move(factory)](void* output, const void* type) -> std::unique_ptr<IDataWriter>
                             {
                               // The writer writes a JsonType: any other output type gets none (casting it would be undefined).
                               return type == &kJsonTypeTag<JsonType> ? factory(*static_cast<JsonType*>(output)) : nullptr;
                             });
  }

  // Registers the JSON writer unless one is registered for the MIME type already;
  // false when it was (for code that can't know whether the static registrar ran).
  template<typename JsonType>
  bool registerJsonWriterIfAbsent(std::string_view mimeType, WriterFactory<JsonType> factory) noexcept
  {
    return registerErasedJsonWriterIfAbsent(mimeType,
                                            [factory = std::move(factory)](void* output, const void* type) -> std::unique_ptr<IDataWriter>
                                            {
                                              // The writer writes a JsonType: any other output type gets none (casting it would be undefined).
                                              return type == &kJsonTypeTag<JsonType> ? factory(*static_cast<JsonType*>(output)) : nullptr;
                                            });
  }

  // Register protobuf writer (writes to google::protobuf::Message)
  void registerProtobufWriter(std::string_view mimeType, WriterFactory<google::protobuf::Message> factory) noexcept;

  // Generic template interface for creating readers
  template<typename T>
  std::unique_ptr<IDataReader> createReader(std::string_view mimeType, const T& data) const noexcept
  {
    if constexpr (std::is_same_v<T, std::string>)
    {
      return createStringReader(mimeType, data);
    }
    else if constexpr (std::is_base_of_v<google::protobuf::Message, T>)
    {
      return createProtobufReader(mimeType, data);
    }
    else
    {
      static_assert(std::is_same_v<T, std::string> || std::is_base_of_v<google::protobuf::Message, T>,
                    "createReader only supports std::string or "
                    "google::protobuf::Message types");
      return nullptr;
    }
  }

  // Generic template interface for creating writers
  // Supports nlohmann::json, rapidjson::Document, and google::protobuf::Message
  template<typename T>
  std::unique_ptr<IDataWriter> createWriter(std::string_view mimeType, T& output) const noexcept
  {
    if constexpr (std::is_base_of_v<google::protobuf::Message, T>)
    {
      return createProtobufWriter(mimeType, output);
    }
    else
    {
      // JSON types (nlohmann::json, rapidjson::Document, etc.)
      return createErasedJsonWriter(mimeType, &output, &kJsonTypeTag<T>);
    }
  }

private:
  // A JSON writer over a type-erased output; nullptr when the output isn't the type it writes.
  using ErasedWriterFactory = std::function<std::unique_ptr<IDataWriter>(void*, const void*)>;

  AdapterRegistry()                                  = default;
  AdapterRegistry(const AdapterRegistry&)            = delete;
  AdapterRegistry& operator=(const AdapterRegistry&) = delete;

  void registerErasedJsonWriter(std::string_view mimeType, ErasedWriterFactory factory) noexcept;
  bool registerErasedJsonWriterIfAbsent(std::string_view mimeType, ErasedWriterFactory factory) noexcept;

  // nullptr when nothing is registered for the MIME type
  std::unique_ptr<IDataReader> createStringReader(std::string_view mimeType, const std::string& data) const noexcept;
  std::unique_ptr<IDataReader> createProtobufReader(std::string_view mimeType, const google::protobuf::Message& data) const noexcept;
  std::unique_ptr<IDataWriter> createErasedJsonWriter(std::string_view mimeType, void* output, const void* type) const noexcept;
  std::unique_ptr<IDataWriter> createProtobufWriter(std::string_view mimeType, google::protobuf::Message& output) const noexcept;

  std::map<std::string, StringReaderFactory> stringReaders_;
  std::map<std::string, ProtobufReaderFactory> protobufReaders_;

  // Type-erased JSON writer factories (nlohmann::json, rapidjson::Document,
  // etc.)
  std::map<std::string, ErasedWriterFactory> jsonWriters_;

  // Protobuf writer factories
  std::map<std::string, WriterFactory<google::protobuf::Message>> protobufWriters_;
};

} // namespace boxpp
