#pragma once

#include <boxpp/adapters/DataReader.hpp>
#include <boxpp/model/CreateResult.hpp>

#include <string_view>

namespace boxpp
{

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
class ModelValidator
{
public:
  /// Result type for creation operations
  using CreateResult = boxpp::CreateResult<ModelT>;

  virtual ~ModelValidator() noexcept = default;

  /**
   * @brief Create a model instance from a data reader.
   *
   * Validates the data in the reader and, if valid, constructs a model
   * instance.
   *
   * @param reader The data source to read and validate from
   * @return The valid model, or the error
   */
  virtual CreateResult create(DataReader& reader) noexcept = 0;

  /**
   * @brief Create a model instance from raw data using a MIME type.
   *
   * Convenience method that creates the appropriate reader via DataReaderFactory
   * and delegates to create(DataReader&).
   *
   * @tparam T The data type (std::string or google::protobuf::Message)
   * @param mimeType The MIME type to select the reader (e.g.,
   * "application/json")
   * @param data The raw data to parse and validate
   * @return The valid model, or the error (also when no reader is registered for the MIME type)
   */
  template<typename T>
  CreateResult create(std::string_view mimeType, const T& data) noexcept;
};

/// The model a generated validator builds: AccountData for AccountDataValidator. A validator's
/// CreateResult holds the model it built as a std::shared_ptr; this is the type it points to.
template<typename Validator>
using ModelOf = typename decltype(Validator::CreateResult::model)::element_type;

} // namespace boxpp

#include "ModelValidator.tpp"
