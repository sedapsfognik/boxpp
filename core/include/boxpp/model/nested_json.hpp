#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/data_writer.hpp>
#include <boxpp/model/model_validator.hpp>

#include <type_traits>

namespace boxpp
{

// How a generated validator writes a nested model or an array field: as JSON text,
// handed to IDataWriter::setRawJsonField. Defined in nested_json.cpp, so a
// validator does not compile a JSON library.

/// What `write` writes (Validator::write(model, writer)) through the
/// application/json writer, as JSON text; the write's error otherwise.
WriteResult<std::string> writeNestedJson(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept;

/// A JSON array, filled element by element.
class JsonArrayText
{
public:
  JsonArrayText() noexcept;
  ~JsonArrayText() noexcept;
  JsonArrayText(const JsonArrayText&)            = delete;
  JsonArrayText& operator=(const JsonArrayText&) = delete;

  /// A number, a bool or a string; an enum as its underlying integer.
  template<typename T>
  void add(const T& value) noexcept
  {
    if constexpr (std::is_same_v<T, bool>)
    {
      addBool(value);
    }
    else if constexpr (std::is_enum_v<T>)
    {
      add(static_cast<std::underlying_type_t<T>>(value));
    }
    else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>)
    {
      addSigned(static_cast<std::int64_t>(value));
    }
    else if constexpr (std::is_integral_v<T>)
    {
      addUnsigned(static_cast<std::uint64_t>(value));
    }
    else if constexpr (std::is_floating_point_v<T>)
    {
      addDouble(static_cast<double>(value));
    }
    else
    {
      static_assert(std::is_constructible_v<std::string, const T&>, "JsonArrayText::add takes a number, a bool, an enum or a string");
      addString(std::string(value));
    }
  }

  /// A nested model, written as by writeNestedJson(); the write's error otherwise.
  std::optional<std::string> addModel(const std::function<WriteResult<>(IDataWriter&)>& write) noexcept;

  /// The array as JSON text.
  std::string str() const noexcept;

private:
  void addBool(bool value) noexcept;
  void addSigned(std::int64_t value) noexcept;
  void addUnsigned(std::uint64_t value) noexcept;
  void addDouble(double value) noexcept;
  void addString(const std::string& value) noexcept;

  struct Elements;
  std::unique_ptr<Elements> elements_;
};

} // namespace boxpp
