#pragma once

#include <cstddef>
#include <functional>
#include <string>

#include <boxpp/types/strong_type.hpp>

namespace boxpp
{

/// A UUID — boxpp's `uuid` type (spec/types/uuid.yaml).
///
/// Text in the standard 8-4-4-4-12 hexadecimal form on the wire and in value().
/// Only create() (validates the form) and generate() make one; there is no
/// conversion to or from any other type.
class Uuid final
{
public:
  using value_type = std::string;

  /// Validates the 8-4-4-4-12 form (any letter case); the text is kept as given.
  static ValueResult<Uuid> create(std::string value) noexcept;

  /// A new random UUID (version 4, RFC 9562), in lower case.
  static Uuid generate();

  const std::string& value() const noexcept
  {
    return value_;
  }

  bool operator==(const Uuid& other) const noexcept
  {
    return value_ == other.value_;
  }
  bool operator!=(const Uuid& other) const noexcept
  {
    return value_ != other.value_;
  }
  bool operator<(const Uuid& other) const noexcept
  {
    return value_ < other.value_;
  }

private:
  friend struct detail::StrongTypeAccess;
  explicit Uuid(std::string value) noexcept : value_(std::move(value))
  {
  }

  std::string value_;
};

} // namespace boxpp

template<>
struct std::hash<boxpp::Uuid>
{
  std::size_t operator()(const boxpp::Uuid& v) const noexcept
  {
    return std::hash<std::string>{}(v.value());
  }
};
