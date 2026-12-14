#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ledger::pg
{

// A statement's parameters for libpq's PQexecParams, as text ($1, $2, …): each add returns the
// placeholder to put in the statement, cast to its type; an absent value is NULL.
class SqlParameters
{
public:
  std::string add(const std::optional<std::string>& value, const std::string& type) noexcept;
  std::string number(std::int64_t value) noexcept;
  std::string text(const std::string& value) noexcept;
  std::string flag(bool value) noexcept;

  // One pointer per parameter, nullptr for NULL; valid while this object lives and isn't added to.
  std::vector<const char*> pointers() const noexcept;
  std::int32_t count() const noexcept;

private:
  std::vector<std::optional<std::string>> values_;
};

} // namespace ledger::pg
