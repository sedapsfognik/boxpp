#pragma once

#include "DataReader.hpp"
#include "DataWriter.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>

#include <string_view>

// Only named here: a reader or writer for a protobuf message is created where the
// message's own (generated) header is included.
namespace google::protobuf
{
class Message;
} // namespace google::protobuf

namespace boxpp
{

/// The readers and writers by MIME type. Adapters register themselves during static
/// initialisation (in their .cpp); a MIME type registered twice is a programming error, and
/// boxpp::fatal() aborts.
class AdapterRegistry
{
public:
  /// A reader over text (JSON, a query string, form data…).
  using StringReaderFactory = std::function<std::unique_ptr<DataReader>(const std::string&)>;
  /// A reader over a protobuf message.
  using ProtobufReaderFactory = std::function<std::unique_ptr<DataReader>(const google::protobuf::Message&)>;
  /// A writer into an output object of type Output (a JSON document, a protobuf message).
  template<typename Output>
  using WriterFactory = std::function<std::unique_ptr<DataWriter>(Output&)>;

  static AdapterRegistry& instance() noexcept;

  void registerStringReader(std::string_view mimeType, StringReaderFactory factory) noexcept;
  void registerProtobufReader(std::string_view mimeType, ProtobufReaderFactory factory) noexcept;

  /// Registers the writer into a JsonType document (nlohmann::json or rapidjson::Document).
  template<typename JsonType>
  void registerJsonWriter(std::string_view mimeType, WriterFactory<JsonType> factory) noexcept;

  /// Registers the JSON writer unless one is registered for the MIME type already;
  /// false when it was (for code that can't know whether the static registrar ran).
  template<typename JsonType>
  bool registerJsonWriterIfAbsent(std::string_view mimeType, WriterFactory<JsonType> factory) noexcept;

  void registerProtobufWriter(std::string_view mimeType, WriterFactory<google::protobuf::Message> factory) noexcept;

  /// A reader over `data`, or nullptr when nothing is registered for the MIME type.
  std::unique_ptr<DataReader> createReader(std::string_view mimeType, const std::string& data) const noexcept;
  std::unique_ptr<DataReader> createReader(std::string_view mimeType, const google::protobuf::Message& data) const noexcept;

  /// A writer into `output` (a JSON document or a protobuf message), or nullptr when nothing
  /// is registered for the MIME type and the output's type.
  template<typename Output>
  std::unique_ptr<DataWriter> createWriter(std::string_view mimeType, Output& output) const noexcept;

private:
  /// A JSON writer over a type-erased output: the output and its type's kJsonTypeTag
  /// address; nullptr when the output isn't the type it writes.
  using ErasedWriterFactory = std::function<std::unique_ptr<DataWriter>(void*, const void*)>;

  AdapterRegistry() noexcept                         = default;
  AdapterRegistry(const AdapterRegistry&)            = delete;
  AdapterRegistry& operator=(const AdapterRegistry&) = delete;

  template<typename JsonType>
  static ErasedWriterFactory eraseJsonWriterFactory(WriterFactory<JsonType> factory) noexcept;

  void registerErasedJsonWriter(std::string_view mimeType, ErasedWriterFactory factory) noexcept;
  bool registerErasedJsonWriterIfAbsent(std::string_view mimeType, ErasedWriterFactory factory) noexcept;

  // nullptr when nothing is registered for the MIME type
  std::unique_ptr<DataWriter> createErasedJsonWriter(std::string_view mimeType, void* output, const void* type) const noexcept;
  std::unique_ptr<DataWriter> createProtobufWriter(std::string_view mimeType, google::protobuf::Message& output) const noexcept;

  std::map<std::string, StringReaderFactory> stringReaders_;
  std::map<std::string, ProtobufReaderFactory> protobufReaders_;
  std::map<std::string, ErasedWriterFactory> jsonWriters_;
  std::map<std::string, WriterFactory<google::protobuf::Message>> protobufWriters_;
};

} // namespace boxpp

#include "AdapterRegistry.tpp"
