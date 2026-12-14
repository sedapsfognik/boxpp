#pragma once

#include <boxpp/adapters/DataReaderFactory.hpp>
#include <boxpp/model/NoCodecRegistered.hpp>

namespace boxpp
{

template<typename ModelT>
IModelValidator<ModelT>::~IModelValidator() noexcept = default;

template<typename ModelT>
template<typename T>
typename IModelValidator<ModelT>::CreateResult IModelValidator<ModelT>::create(const std::string_view mimeType, const T& data) noexcept
{
  const std::unique_ptr<IDataReader> reader = DataReaderFactory::createReader(mimeType, data);
  if (!reader)
  {
    return {nullptr, noCodecRegistered("reader", mimeType)};
  }
  return create(*reader);
}

} // namespace boxpp
