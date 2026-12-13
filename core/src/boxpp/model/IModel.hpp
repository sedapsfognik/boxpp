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
class IModel
{
public:
  virtual ~IModel() = default;

  using Ptr  = std::shared_ptr<IModel>;
  using CPtr = std::shared_ptr<const IModel>;

protected:
  // Only derived classes can construct
  IModel()                         = default;
  IModel(const IModel&)            = default;
  IModel(IModel&&)                 = default;
  IModel& operator=(const IModel&) = default;
  IModel& operator=(IModel&&)      = default;
};

} // namespace boxpp
