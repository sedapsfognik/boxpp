#pragma once

#include "adapter_registry.hpp"
#include "data_reader.hpp"

#include <memory>
#include <string>

#include <google/protobuf/message.h>

#include <string_view>

namespace boxpp
{

class DataReaderFactory
{
public:
  // Create a reader based on MIME type
  // Supports: "application/json", "application/x-www-form-urlencoded",
  // "text/plain",
  //           "multipart/form-data" (string-based), "application/x-protobuf"
  //           (protobuf::Message)
  template<typename T>
  static std::unique_ptr<IDataReader> createReader(std::string_view mimeType, const T& data)
  {
    return AdapterRegistry::instance().createReader(mimeType, data);
  }
};

} // namespace boxpp