#pragma once

#include "adapter_registry.hpp"
#include "data_writer.hpp"

#include <memory>
#include <string>

#include <google/protobuf/message.h>

#include <string_view>

namespace boxpp
{

class DataWriterFactory
{
public:
  // Create a writer based on MIME type
  // Supports: "application/json" (json types), "application/x-protobuf"
  // (protobuf::Message&) Writers accept an output reference where they write
  // data directly
  template<typename T>
  static std::unique_ptr<IDataWriter> createWriter(std::string_view mimeType, T& output)
  {
    return AdapterRegistry::instance().createWriter(mimeType, output);
  }
};

} // namespace boxpp