#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include <string_view>

namespace boxpp
{

/// One kind's resources by name, in the order the spec declares them (the generated settings model). Each entry holds its
/// settings (known from the start) and the resource (created by BaseService::start()).
template<typename Resource, typename ResourceSettings>
class NamedResources
{
public:
  struct Entry
  {
    std::string name;
    std::shared_ptr<const ResourceSettings> settings;
    std::unique_ptr<Resource> resource;
  };

  /// `kind` names the resources in messages: "http", "postgres", …
  explicit NamedResources(std::string kind) noexcept;

  const std::string& kind() const noexcept;

  /// The new entry; the reference stays valid when more entries are added.
  Entry& add(std::string name, std::shared_ptr<const ResourceSettings> settings) noexcept;

  /// Whether `name` is an entry whose resource start() created.
  bool has(std::string_view name) const noexcept;

  /// The resource. No such resource, or one used before start() created it, is a
  /// programming error (the spec declares every name): boxpp::fatal names the
  /// service, the kind and what is configured.
  Resource& get(std::string_view name, const std::string& service) const noexcept;

  /// The settings of `name`. No such entry is boxpp::fatal, as in get().
  std::shared_ptr<const ResourceSettings> settings(std::string_view name, const std::string& service) const noexcept;

  std::vector<std::string> names() const noexcept;

  typename std::deque<Entry>::iterator begin() noexcept;
  typename std::deque<Entry>::iterator end() noexcept;
  typename std::deque<Entry>::const_iterator begin() const noexcept;
  typename std::deque<Entry>::const_iterator end() const noexcept;

  bool empty() const noexcept;

  std::uint64_t size() const noexcept;

private:
  const Entry* find(std::string_view name) const noexcept;

  /// The fatal message for a name that is not configured.
  std::string notConfiguredMessage(std::string_view name, const std::string& service) const noexcept;

  std::string kind_;
  std::deque<Entry> entries_; // a deque: add() never moves the entries already there
};

} // namespace boxpp

#include <boxpp/service/NamedResources.tpp>
