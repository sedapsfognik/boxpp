#include <boxpp/adapters/AdapterRegistry.hpp>
#include <boxpp/adapters/DataReaderFactory.hpp>

namespace boxpp
{

std::unique_ptr<IDataReader> DataReaderFactory::createReader(const std::string_view mimeType, const std::string& data) noexcept
{
  return AdapterRegistry::instance().createReader(mimeType, data);
}

std::unique_ptr<IDataReader> DataReaderFactory::createReader(const std::string_view mimeType, const google::protobuf::Message& data) noexcept
{
  return AdapterRegistry::instance().createReader(mimeType, data);
}

} // namespace boxpp
