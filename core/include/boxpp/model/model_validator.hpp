#pragma once

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <boxpp/adapters/data_reader.hpp>
#include <boxpp/adapters/data_writer.hpp>
#include <boxpp/adapters/reader_factory.hpp>

#include <string_view>

namespace boxpp
{

/// Result of a create() operation.
/// - model: the constructed model instance (nullptr on error)
/// - error: validation error message
template<typename ModelT>
struct CreateResult
{
  std::shared_ptr<ModelT> model    = nullptr;
  std::optional<std::string> error = std::nullopt;

  bool ok() const noexcept
  {
    return !error.has_value();
  }
};

/// "No <what> registered for MIME type: <mime>". Built with append, not `"…" + std::string(…)`:
/// GCC 13 reports a false -Warray-bounds on that operator+ once it is inlined at -O2.
inline std::string noCodecRegistered(std::string_view what, std::string_view mimeType)
{
  std::string message = "No ";
  message.append(what).append(" registered for MIME type: ").append(mimeType);
  return message;
}

/// Result of a write() operation.
/// - error: validation or write error message
/// - id:    inserted/affected row id (SQL inserts)
/// - data:  serialized output object (JSON, protobuf, etc.) — present when DataT != void
template<typename DataT = void>
struct WriteResult
{
  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;
  std::optional<DataT> data        = std::nullopt;

  bool ok() const noexcept
  {
    return !error.has_value();
  }
};

template<>
struct WriteResult<void>
{
  std::optional<std::string> error = std::nullopt;
  std::optional<int64_t> id        = std::nullopt;

  bool ok() const noexcept
  {
    return !error.has_value();
  }
};

/**
 * @brief Base interface for all model validators.
 *
 * Validators serve as factories for their associated model types.
 * They provide:
 *   - create() methods to construct validated model instances
 *   - write() method to serialize models to a writer
 *
 * Since models are immutable and can only be created through validators,
 * the write() method does not need to validate - objects are guaranteed
 * valid by construction.
 *
 * @tparam ModelT The model type this validator creates and serializes
 */
template<typename ModelT>
class IModelValidator
{
public:
  virtual ~IModelValidator() = default;

  /// Result type for creation operations
  using CreateResult = boxpp::CreateResult<ModelT>;

  /**
   * @brief Create a model instance from a data reader.
   *
   * Validates the data in the reader and, if valid, constructs a model
   * instance.
   *
   * @param reader The data source to read and validate from
   * @return A pair containing either the valid model pointer or an error
   * message
   */
  virtual CreateResult create(IDataReader& reader) = 0;

  /**
   * @brief Create a model instance from raw data using a MIME type.
   *
   * Convenience method that creates the appropriate reader via DataReaderFactory
   * and delegates to create(IDataReader&).
   *
   * @tparam T The data type (std::string or google::protobuf::Message)
   * @param mimeType The MIME type to select the reader (e.g.,
   * "application/json")
   * @param data The raw data to parse and validate
   * @return A pair containing either the valid model pointer or an error
   * message
   */
  template<typename T>
  CreateResult create(std::string_view mimeType, const T& data)
  {
    const auto reader = DataReaderFactory::createReader(mimeType, data);
    if (!reader)
    {
      return {nullptr, noCodecRegistered("reader", mimeType)};
    }
    return create(*reader);
  }
};

} // namespace boxpp
