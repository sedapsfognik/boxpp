#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <boxpp/types/strong_type.hpp>

namespace boxpp
{

/// Binary data as base64 text — boxpp's `base64` type (spec/types/base64.yaml).
///
/// value() is the encoded text (standard alphabet, '=' padding), which is what
/// travels on the wire. encode() builds one from bytes, decode() gives the
/// bytes back. Only create() (validates the text) and encode() make one.
class Base64 final
{
public:
  using value_type = std::string;

  /// Validates standard base64 text with padding; "" (no data) is valid.
  static ValueResult<Base64> create(std::string value) noexcept;

  static Base64 encode(const std::vector<uint8_t>& bytes);
  static Base64 encode(std::string_view bytes);

  /// The decoded bytes (always succeeds: the text was validated).
  std::vector<uint8_t> decode() const;

  const std::string& value() const noexcept
  {
    return value_;
  }

  bool operator==(const Base64& other) const noexcept
  {
    return value_ == other.value_;
  }
  bool operator!=(const Base64& other) const noexcept
  {
    return value_ != other.value_;
  }
  bool operator<(const Base64& other) const noexcept
  {
    return value_ < other.value_;
  }

private:
  friend struct detail::StrongTypeAccess;
  explicit Base64(std::string value) noexcept : value_(std::move(value))
  {
  }

  std::string value_;
};

} // namespace boxpp

template<>
struct std::hash<boxpp::Base64>
{
  std::size_t operator()(const boxpp::Base64& v) const noexcept
  {
    return std::hash<std::string>{}(v.value());
  }
};
