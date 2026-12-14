#pragma once

#include <memory>

namespace boxpp
{

/**
 * @brief Base interface for all generated model classes.
 *
 * All generated models inherit from this class, providing a common
 * base type for polymorphic operations. Models are immutable - they
 * can only be created through their associated validator class.
 *
 * @note Models have no read/write methods. Serialization is handled
 *       by the validator's create() and write() methods.
 */
class Model
{
public:
  virtual ~Model() noexcept = default;

  using Ptr  = std::shared_ptr<Model>;
  using CPtr = std::shared_ptr<const Model>;

protected:
  // Only derived classes can construct
  Model() noexcept                              = default;
  Model(const Model& other) noexcept            = default;
  Model(Model&& other) noexcept                 = default;
  Model& operator=(const Model& other) noexcept = default;
  Model& operator=(Model&& other) noexcept      = default;
};

} // namespace boxpp
