#include <boxpp/Fatal.hpp>
#include <boxpp/adapters/AdapterRegistry.hpp>

namespace boxpp
{

namespace
{
// False when the MIME type already has a factory of this kind (the map is unchanged).
template<typename Map, typename Factory>
bool registerIfAbsent(Map& map, std::string_view mimeType, Factory factory) noexcept
{
  return map.emplace(std::string(mimeType), std::move(factory)).second;
}

// A MIME type registered twice is a programming error at static initialisation.
template<typename Map, typename Factory>
void registerOnce(Map& map, std::string_view kind, std::string_view mimeType, Factory factory) noexcept
{
  if (!registerIfAbsent(map, mimeType, std::move(factory)))
  {
    fatal("Duplicate " + std::string(kind) + " registration for MIME type: " + std::string(mimeType));
  }
}
} // namespace

AdapterRegistry::AdapterRegistry() noexcept = default;

AdapterRegistry& AdapterRegistry::instance() noexcept
{
  static AdapterRegistry registry;
  return registry;
}

void AdapterRegistry::registerStringReader(std::string_view mimeType, StringReaderFactory factory) noexcept
{
  registerOnce(stringReaders_, "string reader", mimeType, std::move(factory));
}

void AdapterRegistry::registerProtobufReader(std::string_view mimeType, ProtobufReaderFactory factory) noexcept
{
  registerOnce(protobufReaders_, "protobuf reader", mimeType, std::move(factory));
}

void AdapterRegistry::registerErasedJsonWriter(std::string_view mimeType, ErasedWriterFactory factory) noexcept
{
  registerOnce(jsonWriters_, "JSON writer", mimeType, std::move(factory));
}

bool AdapterRegistry::registerErasedJsonWriterIfAbsent(std::string_view mimeType, ErasedWriterFactory factory) noexcept
{
  return registerIfAbsent(jsonWriters_, mimeType, std::move(factory));
}

void AdapterRegistry::registerProtobufWriter(std::string_view mimeType, WriterFactory<google::protobuf::Message> factory) noexcept
{
  registerOnce(protobufWriters_, "protobuf writer", mimeType, std::move(factory));
}

std::unique_ptr<IDataReader> AdapterRegistry::createReader(std::string_view mimeType, const std::string& data) const noexcept
{
  const auto it = stringReaders_.find(std::string(mimeType));
  return it != stringReaders_.end() ? it->second(data) : nullptr;
}

std::unique_ptr<IDataReader> AdapterRegistry::createReader(std::string_view mimeType, const google::protobuf::Message& data) const noexcept
{
  const auto it = protobufReaders_.find(std::string(mimeType));
  return it != protobufReaders_.end() ? it->second(data) : nullptr;
}

std::unique_ptr<IDataWriter> AdapterRegistry::createErasedJsonWriter(std::string_view mimeType, void* output, const void* type) const noexcept
{
  const auto it = jsonWriters_.find(std::string(mimeType));
  return it != jsonWriters_.end() ? it->second(output, type) : nullptr;
}

std::unique_ptr<IDataWriter> AdapterRegistry::createProtobufWriter(std::string_view mimeType, google::protobuf::Message& output) const noexcept
{
  const auto it = protobufWriters_.find(std::string(mimeType));
  return it != protobufWriters_.end() ? it->second(output) : nullptr;
}

} // namespace boxpp
