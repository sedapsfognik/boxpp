#pragma once

#include <boxpp/adapters/DataReaderFactory.hpp>
#include <boxpp/model/NoCodecRegistered.hpp>

namespace boxpp
{

template<typename ModelT>
template<typename T>
typename ModelValidator<ModelT>::CreateResult ModelValidator<ModelT>::create(const std::string_view mimeType, const T& data) noexcept
{
  const std::unique_ptr<DataReader> reader = DataReaderFactory::createReader(mimeType, data);
  if (!reader)
  {
    return {nullptr, noCodecRegistered("reader", mimeType)};
  }

  return create(*reader);
}

} // namespace boxpp
