#pragma once

#include <utility>

#include <boxpp/adapters/detail/JsonTypeTag.hpp>

#include <type_traits>

namespace boxpp
{

template<typename JsonType>
AdapterRegistry::ErasedWriterFactory AdapterRegistry::eraseJsonWriterFactory(WriterFactory<JsonType> factory) noexcept
{
  return [factory = std::move(factory)](void* output, const void* type) -> std::unique_ptr<IDataWriter>
  {
    // The writer writes a JsonType: any other output type gets none (casting it would be undefined).
    return type == &detail::kJsonTypeTag<JsonType> ? factory(*static_cast<JsonType*>(output)) : nullptr;
  };
}

template<typename JsonType>
void AdapterRegistry::registerJsonWriter(const std::string_view mimeType, WriterFactory<JsonType> factory) noexcept
{
  registerErasedJsonWriter(mimeType, eraseJsonWriterFactory<JsonType>(std::move(factory)));
}

template<typename JsonType>
bool AdapterRegistry::registerJsonWriterIfAbsent(const std::string_view mimeType, WriterFactory<JsonType> factory) noexcept
{
  return registerErasedJsonWriterIfAbsent(mimeType, eraseJsonWriterFactory<JsonType>(std::move(factory)));
}

template<typename Output>
std::unique_ptr<IDataWriter> AdapterRegistry::createWriter(const std::string_view mimeType, Output& output) const noexcept
{
  // A generated validator's write<Output>() asks for either kind of output.
  if constexpr (std::is_base_of_v<google::protobuf::Message, Output>)
  {
    return createProtobufWriter(mimeType, output);
  }
  else
  {
    return createErasedJsonWriter(mimeType, &output, &detail::kJsonTypeTag<Output>);
  }
}

} // namespace boxpp
