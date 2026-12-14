#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/IDataWriter.hpp>
#include <boxpp/service/ModelSerialization.hpp>
#include <boxpp/service/detail/JsonWriting.hpp>

#include <string_view>

namespace boxpp
{

namespace detail
{

// serializeModel picks one of these two overloads: the second, for a list (std::vector<Element>),
// or the first, for any other model.

template<typename Validator, typename Model>
WriteResult<std::string> serializeOneOrList(const Model& model, const std::string_view mimeType) noexcept
{
  if (mimeType == "application/json")
  {
    return writeJson(mimeType,
                     [&model](IDataWriter& writer)
                     {
                       return Validator::write(model, writer);
                     });
  }
  // Protobuf or another MIME type: the validator writes it.
  WriteResult<std::string> written = Validator::template write<std::string>(model, mimeType);
  if (written.error)
  {
    written.error = "Serialization error: " + *written.error;
  }
  else if (!written.data)
  {
    written.error = "Serialization error: nothing written for " + std::string(mimeType);
  }
  return written;
}

template<typename Validator, typename Element>
WriteResult<std::string> serializeOneOrList(const std::vector<Element>& list, const std::string_view mimeType) noexcept
{
  return writeJsonList(mimeType,
                       list.size(),
                       [&list](const std::uint64_t i, IDataWriter& writer)
                       {
                         const Element* const element = elementAt(list, i);
                         return element == nullptr ? WriteResult<>{"no element " + std::to_string(i), std::nullopt} : Validator::write(*element, writer);
                       });
}

} // namespace detail

template<typename Model, typename Validator>
WriteResult<std::string> serializeModel(const Model& model, const std::string_view mimeType) noexcept
{
  return detail::serializeOneOrList<Validator>(model, mimeType);
}

} // namespace boxpp
