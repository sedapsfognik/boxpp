#pragma once

#include <memory>
#include <string>

namespace boxpp
{

/// One declared resource's settings, by the name the spec's `resources:` gives it (ServiceResources.hpp):
/// the field of the service's settings model, shared with the whole model.
template<typename ResourceSettings>
struct NamedSettings
{
  std::string name;
  std::shared_ptr<const ResourceSettings> settings;
};

} // namespace boxpp
