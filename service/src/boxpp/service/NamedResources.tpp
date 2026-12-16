#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/NamedResources.hpp>
#include <boxpp/service/ResourceNames.hpp>

#include <string_view>

namespace boxpp
{

template<typename Resource, typename ResourceSettings>
NamedResources<Resource, ResourceSettings>::NamedResources(std::string kind) noexcept : kind_(std::move(kind))
{
}

template<typename Resource, typename ResourceSettings>
const std::string& NamedResources<Resource, ResourceSettings>::kind() const noexcept
{
  return kind_;
}

template<typename Resource, typename ResourceSettings>
typename NamedResources<Resource, ResourceSettings>::Entry&
NamedResources<Resource, ResourceSettings>::add(std::string name, std::shared_ptr<const ResourceSettings> settings) noexcept
{
  return entries_.emplace_back(Entry{std::move(name), std::move(settings), nullptr});
}

template<typename Resource, typename ResourceSettings>
bool NamedResources<Resource, ResourceSettings>::has(const std::string_view name) const noexcept
{
  const Entry* const entry = find(name);
  return entry != nullptr && entry->resource != nullptr;
}

template<typename Resource, typename ResourceSettings>
Resource& NamedResources<Resource, ResourceSettings>::get(const std::string_view name, const std::string& service) const noexcept
{
  const Entry* const entry = find(name);
  if (entry == nullptr)
  {
    fatal(notConfiguredMessage(name, service));
  }

  if (entry->resource == nullptr)
  {
    fatal(kind_ + " '" + std::string(name) + "' of service '" + service + "' is used before BaseService::start() created it");
  }

  return *entry->resource;
}

template<typename Resource, typename ResourceSettings>
std::shared_ptr<const ResourceSettings> NamedResources<Resource, ResourceSettings>::settings(const std::string_view name,
                                                                                             const std::string& service) const noexcept
{
  const Entry* const entry = find(name);
  if (entry == nullptr)
  {
    fatal(notConfiguredMessage(name, service));
  }

  return entry->settings;
}

template<typename Resource, typename ResourceSettings>
std::vector<std::string> NamedResources<Resource, ResourceSettings>::names() const noexcept
{
  std::vector<std::string> names;
  for (const Entry& entry : entries_)
  {
    names.push_back(entry.name);
  }

  return names;
}

template<typename Resource, typename ResourceSettings>
typename std::deque<typename NamedResources<Resource, ResourceSettings>::Entry>::iterator NamedResources<Resource, ResourceSettings>::begin() noexcept
{
  return entries_.begin();
}

template<typename Resource, typename ResourceSettings>
typename std::deque<typename NamedResources<Resource, ResourceSettings>::Entry>::iterator NamedResources<Resource, ResourceSettings>::end() noexcept
{
  return entries_.end();
}

template<typename Resource, typename ResourceSettings>
typename std::deque<typename NamedResources<Resource, ResourceSettings>::Entry>::const_iterator
NamedResources<Resource, ResourceSettings>::begin() const noexcept
{
  return entries_.begin();
}

template<typename Resource, typename ResourceSettings>
typename std::deque<typename NamedResources<Resource, ResourceSettings>::Entry>::const_iterator NamedResources<Resource, ResourceSettings>::end() const noexcept
{
  return entries_.end();
}

template<typename Resource, typename ResourceSettings>
bool NamedResources<Resource, ResourceSettings>::empty() const noexcept
{
  return entries_.empty();
}

template<typename Resource, typename ResourceSettings>
std::uint64_t NamedResources<Resource, ResourceSettings>::size() const noexcept
{
  return entries_.size();
}

template<typename Resource, typename ResourceSettings>
const typename NamedResources<Resource, ResourceSettings>::Entry* NamedResources<Resource, ResourceSettings>::find(const std::string_view name) const noexcept
{
  for (const Entry& entry : entries_)
  {
    if (entry.name == name)
    {
      return &entry;
    }
  }

  return nullptr;
}

template<typename Resource, typename ResourceSettings>
std::string NamedResources<Resource, ResourceSettings>::notConfiguredMessage(const std::string_view name, const std::string& service) const noexcept
{
  return "service '" + service + "' has no " + kind_ + " named '" + std::string(name) + "' (declared: " + joinResourceNames(names()) + ")";
}

} // namespace boxpp
