#pragma once

// Named resources: a service talks to any number of HTTP servers, MySQL and
// PostgreSQL databases, Redis instances, RabbitMQ connections, WebSocket
// servers and Telegram bots, each known by a name.
//
// The service spec declares the names (its `resources:` block); the settings
// file has one entry per declared name, in a list per kind:
//
//   # spec/service/OrdersService.yaml        // settings.json
//   resources:                                 "postgres": [ { "name": "orders", "host": … } ],
//     postgres: [orders]                       "redis":    [ { "name": "cache", … },
//     redis: [cache, sessions]                              { "name": "sessions", … } ]
//
// The generated service gets a typed accessor per name (ordersPostgres(),
// cacheRedis(), …); BaseService::getPostgres("orders") is the same thing by
// name. Every declared resource must be configured and every configured one
// declared — BaseService::start() refuses to start otherwise.

#include <algorithm>
#include <deque>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace boxpp
{

/// The names a service declares in its spec's `resources:` block, per kind.
/// Generated into every service (`<Service>::declaredResources()`).
struct DeclaredResources
{
  std::vector<std::string> http;
  std::vector<std::string> mysql;
  std::vector<std::string> postgres;
  std::vector<std::string> redis;
  std::vector<std::string> rabbitmq;
  std::vector<std::string> websocket;
  std::vector<std::string> tgbot;
};

/// "a, b, c" — for error messages.
inline std::string joinResourceNames(const std::vector<std::string>& names)
{
  if (names.empty())
  {
    return "none";
  }
  std::string out;
  for (const auto& n : names)
  {
    out += (out.empty() ? "" : ", ") + n;
  }
  return out;
}

/// The problems between what a service declares for one kind and what its
/// settings configure: a duplicate entry, a declared name with no entry, an
/// entry whose name is not declared. Empty when they match.
inline std::vector<std::string> checkResourceNames(const std::string& kind,
                                                   const std::vector<std::string>& declared,
                                                   const std::vector<std::string>& configured)
{
  std::vector<std::string> errors;
  for (std::size_t i = 0; i < configured.size(); ++i)
  {
    if (std::find(configured.begin(), configured.begin() + static_cast<std::ptrdiff_t>(i), configured[i]) !=
        configured.begin() + static_cast<std::ptrdiff_t>(i))
    {
      errors.push_back("settings '" + kind + "' has two entries named '" + configured[i] + "'");
    }
    else if (std::find(declared.begin(), declared.end(), configured[i]) == declared.end())
    {
      errors.push_back("settings '" + kind + "' has an entry '" + configured[i] +
                       "' that the service spec does not declare (resources." + kind +
                       ": " + joinResourceNames(declared) + ")");
    }
  }
  for (const auto& name : declared)
  {
    if (std::find(configured.begin(), configured.end(), name) == configured.end())
    {
      errors.push_back("the service spec declares " + kind + " '" + name + "' but settings '" + kind +
                       "' has no entry named '" + name + "'");
    }
  }
  return errors;
}

/// One kind's instances by name, in declaration order. Each entry holds its
/// settings (known from the start) and the resource (created by
/// BaseService::start()).
template<typename Resource, typename SettingsT>
class NamedResources
{
public:
  struct Entry
  {
    std::string name;
    std::shared_ptr<const SettingsT> settings;
    std::unique_ptr<Resource> resource;
  };

  explicit NamedResources(std::string kind)
    : kind_(std::move(kind))
  {
  }

  const std::string& kind() const noexcept
  {
    return kind_;
  }

  /// The new entry; the reference stays valid when more entries are added.
  Entry& add(std::string name, std::shared_ptr<const SettingsT> settings)
  {
    entries_.push_back(Entry{ std::move(name), std::move(settings), nullptr });
    return entries_.back();
  }

  bool has(std::string_view name) const noexcept
  {
    const Entry* e = find(name);
    return e != nullptr && e->resource != nullptr;
  }

  /// The resource; throws std::logic_error naming the service, the kind and
  /// what is configured when there is no such resource (or it is not started).
  Resource& get(std::string_view name, const std::string& service) const
  {
    const Entry* e = find(name);
    if (e == nullptr)
    {
      throw std::logic_error(missing(name, service));
    }
    if (e->resource == nullptr)
    {
      throw std::logic_error(kind_ + " '" + std::string(name) + "' of service '" + service +
                             "' is used before BaseService::start() created it");
    }
    return *e->resource;
  }

  std::shared_ptr<const SettingsT> settings(std::string_view name, const std::string& service) const
  {
    const Entry* e = find(name);
    if (e == nullptr)
    {
      throw std::logic_error(missing(name, service));
    }
    return e->settings;
  }

  std::vector<std::string> names() const
  {
    std::vector<std::string> out;
    for (const auto& e : entries_)
    {
      out.push_back(e.name);
    }
    return out;
  }

  auto begin() noexcept
  {
    return entries_.begin();
  }
  auto end() noexcept
  {
    return entries_.end();
  }
  auto begin() const noexcept
  {
    return entries_.begin();
  }
  auto end() const noexcept
  {
    return entries_.end();
  }
  bool empty() const noexcept
  {
    return entries_.empty();
  }
  std::size_t size() const noexcept
  {
    return entries_.size();
  }

private:
  const Entry* find(std::string_view name) const noexcept
  {
    for (const auto& e : entries_)
    {
      if (e.name == name)
      {
        return &e;
      }
    }
    return nullptr;
  }

  std::string missing(std::string_view name, const std::string& service) const
  {
    return "service '" + service + "' has no " + kind_ + " named '" + std::string(name) + "' (declared: " +
           joinResourceNames(names()) + ")";
  }

  std::string kind_;
  std::deque<Entry> entries_; // a deque: add() never moves the entries already there
};

} // namespace boxpp
