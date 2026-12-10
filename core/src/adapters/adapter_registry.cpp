#include <boxpp/adapters/adapter_registry.hpp>

#include <stdexcept>

namespace boxpp
{

namespace
{
template<typename Map, typename Factory>
void registerOnce(Map& map, std::string_view kind, std::string_view mimeType, Factory factory)
{
  const std::string key(mimeType);
  if (map.count(key))
  {
    throw std::runtime_error("Duplicate " + std::string(kind) + " registration for MIME type: " + key);
  }
  map[key] = std::move(factory);
}
} // namespace

AdapterRegistry& AdapterRegistry::instance()
{
  static AdapterRegistry registry;
  return registry;
}

void AdapterRegistry::registerStringReader(std::string_view mimeType, StringReaderFactory factory)
{
  registerOnce(stringReaders_, "string reader", mimeType, std::move(factory));
}

void AdapterRegistry::registerProtobufReader(std::string_view mimeType, ProtobufReaderFactory factory)
{
  registerOnce(protobufReaders_, "protobuf reader", mimeType, std::move(factory));
}

void AdapterRegistry::registerErasedJsonWriter(std::string_view mimeType, ErasedWriterFactory factory)
{
  registerOnce(jsonWriters_, "JSON writer", mimeType, std::move(factory));
}

void AdapterRegistry::registerProtobufWriter(std::string_view mimeType, WriterFactory<google::protobuf::Message> factory)
{
  registerOnce(protobufWriters_, "protobuf writer", mimeType, std::move(factory));
}

std::unique_ptr<IDataReader> AdapterRegistry::createStringReader(std::string_view mimeType, const std::string& data) const
{
  const auto it = stringReaders_.find(std::string(mimeType));
  return it != stringReaders_.end() ? it->second(data) : nullptr;
}

std::unique_ptr<IDataReader> AdapterRegistry::createProtobufReader(std::string_view mimeType, const google::protobuf::Message& data) const
{
  const auto it = protobufReaders_.find(std::string(mimeType));
  return it != protobufReaders_.end() ? it->second(data) : nullptr;
}

std::unique_ptr<IDataWriter> AdapterRegistry::createErasedJsonWriter(std::string_view mimeType, void* output) const
{
  const auto it = jsonWriters_.find(std::string(mimeType));
  return it != jsonWriters_.end() ? it->second(output) : nullptr;
}

std::unique_ptr<IDataWriter> AdapterRegistry::createProtobufWriter(std::string_view mimeType, google::protobuf::Message& output) const
{
  const auto it = protobufWriters_.find(std::string(mimeType));
  return it != protobufWriters_.end() ? it->second(output) : nullptr;
}

} // namespace boxpp
