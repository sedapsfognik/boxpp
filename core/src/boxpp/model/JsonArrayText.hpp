#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <boxpp/adapters/IDataWriter.hpp>
#include <boxpp/model/WriteResult.hpp>

namespace boxpp
{

/// A JSON array, filled element by element: how a generated validator writes an array field,
/// as JSON text handed to IDataWriter::setRawJsonField. Defined in JsonArrayText.cpp with the
/// JSON adapter the build compiles, so a validator does not compile a JSON library.
class JsonArrayText
{
public:
  JsonArrayText() noexcept;
  ~JsonArrayText() noexcept;
  JsonArrayText(const JsonArrayText&)            = delete;
  JsonArrayText& operator=(const JsonArrayText&) = delete;

  /// A number, a bool or a string; an enum as its underlying integer.
  template<typename T>
  void add(const T& value) noexcept;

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

#include "JsonArrayText.tpp"
