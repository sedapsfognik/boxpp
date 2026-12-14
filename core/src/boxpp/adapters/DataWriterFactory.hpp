#pragma once

#include "IDataWriter.hpp"

#include <memory>

#include <string_view>

namespace boxpp
{

/// A writer chosen by MIME type, from the writers registered in AdapterRegistry; nullptr when
/// none is registered for it.
class DataWriterFactory
{
public:
  /// A writer into `output`: "application/json" (a JSON document), "application/x-protobuf"
  /// (a protobuf message). The writer writes into `output` directly.
  template<typename Output>
  static std::unique_ptr<IDataWriter> createWriter(std::string_view mimeType, Output& output) noexcept;
};

} // namespace boxpp

#include "DataWriterFactory.tpp"
