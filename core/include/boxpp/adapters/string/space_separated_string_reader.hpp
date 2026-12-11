#pragma once

#include <string>
#include <vector>

#include <boxpp/adapters/data_reader.hpp>

#include <string_view>
#include <unordered_map>

namespace boxpp
{

/// IDataReader over a whitespace-separated string, mapped positionally onto an
/// ordered list of field names.
///
/// This lets free-form text (e.g. a Telegram bot message "42 0.75", a CLI line,
/// a chat command) be parsed into a model with full auto-validation — no
/// hand-parsing in the handler. The constructor splits @p text on runs of ASCII
/// whitespace and binds token[i] to fieldNames[i]; reads then coerce the bound
/// string on demand (exactly like RedisHashReader).
///
/// Arity is strict: if the number of tokens does not equal the number of field
/// names, the reader records an error and every field-read method returns it, so
/// the validator fails with a clear "expected N value(s), got M" message. With
/// lastTakesRest, the last field takes the rest of the line instead (from its
/// first token to the end, inner spacing kept): "/refund 12 broken box" →
/// order_id "12", reason "broken box".
///
/// Nested objects and arrays are not supported by a flat token list and always
/// return an error.
///
/// Usage:
///   boxpp::SpaceSeparatedStringReader reader(msg.text, { "player_id", "percent" });
///   auto [model, err] = PercentPerPlayerValidator::create(reader);
///   if (err) { /* reply with *err */ }
class SpaceSeparatedStringReader : public IDataReader
{
public:
  /// Tokenizes @p text on whitespace and binds the tokens to @p fieldNames by
  /// position. Never throws.
  SpaceSeparatedStringReader(std::string text, std::vector<std::string> fieldNames, bool lastTakesRest = false) noexcept;

  std::string_view getMimeType() const noexcept override;

  std::optional<std::string> hasField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> isNullField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> getInt8Field(std::string_view fieldName, std::optional<int8_t>& value) const noexcept override;
  std::optional<std::string> getInt16Field(std::string_view fieldName, std::optional<int16_t>& value) const noexcept override;
  std::optional<std::string> getInt32Field(std::string_view fieldName, std::optional<int32_t>& value) const noexcept override;
  std::optional<std::string> getInt64Field(std::string_view fieldName, std::optional<int64_t>& value) const noexcept override;

  std::optional<std::string> getUInt8Field(std::string_view fieldName, std::optional<uint8_t>& value) const noexcept override;
  std::optional<std::string> getUInt16Field(std::string_view fieldName, std::optional<uint16_t>& value) const noexcept override;
  std::optional<std::string> getUInt32Field(std::string_view fieldName, std::optional<uint32_t>& value) const noexcept override;
  std::optional<std::string> getUInt64Field(std::string_view fieldName, std::optional<uint64_t>& value) const noexcept override;

  std::optional<std::string> isStringField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getStringField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

  std::optional<std::string> isBoolField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getBoolField(std::string_view fieldName, std::optional<bool>& value) const noexcept override;

  std::optional<std::string> getF32Field(std::string_view fieldName, std::optional<float>& value) const noexcept override;
  std::optional<std::string> getF64Field(std::string_view fieldName, std::optional<double>& value) const noexcept override;

  /// Flat token lists do not support arrays.
  std::optional<std::string> isArrayField(std::string_view fieldName) const noexcept override;
  std::optional<std::string> getArrayFieldSize(std::string_view fieldName, std::uint64_t& size) const noexcept override;
  std::unique_ptr<IDataReader> getArrayFieldElement(std::string_view fieldName, std::uint64_t index) const noexcept override;

  /// Flat token lists do not support nested objects.
  std::optional<std::string> isNestedObjectField(std::string_view fieldName) const noexcept override;
  std::unique_ptr<IDataReader> getNestedObjectField(std::string_view fieldName) const noexcept override;

  std::optional<std::string> getRawJsonField(std::string_view fieldName, std::optional<std::string>& value) const noexcept override;

private:
  std::optional<std::string> arityError_;               ///< Set when token count != field count.
  std::unordered_map<std::string, std::string> values_; ///< fieldName -> token.

  /// Returns a pointer to the bound token or nullptr if the field is absent.
  const std::string* findField(std::string_view fieldName) const noexcept;
};

} // namespace boxpp
