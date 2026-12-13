#pragma once

#include "IDataReader.hpp"

#include <memory>
#include <string>

#include <string_view>

// Only named here: a reader for a protobuf message is created where the message's own
// (generated) header is included.
namespace google::protobuf
{
class Message;
} // namespace google::protobuf

namespace boxpp
{

/// A reader chosen by MIME type, from the readers registered in AdapterRegistry; nullptr when
/// none is registered for it.
class DataReaderFactory
{
public:
  /// Text: "application/json", "application/x-www-form-urlencoded", "text/plain",
  /// "multipart/form-data".
  static std::unique_ptr<IDataReader> createReader(std::string_view mimeType, const std::string& data) noexcept;

  /// A protobuf message: "application/x-protobuf".
  static std::unique_ptr<IDataReader> createReader(std::string_view mimeType, const google::protobuf::Message& data) noexcept;
};

} // namespace boxpp
