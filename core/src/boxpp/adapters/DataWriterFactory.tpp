#pragma once

#include <boxpp/adapters/AdapterRegistry.hpp>

namespace boxpp
{

template<typename Output>
std::unique_ptr<IDataWriter> DataWriterFactory::createWriter(const std::string_view mimeType, Output& output) noexcept
{
  return AdapterRegistry::instance().createWriter(mimeType, output);
}

} // namespace boxpp
