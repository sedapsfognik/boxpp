#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

// A flat reader's field (a Redis hash value, a whitespace-separated token) is text; these read
// it as the number a model field asks for. Each sets `value` and returns nullopt, or returns
// the error that names the field: text that isn't a number, or out of the field's range.
namespace boxpp::detail
{

std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<int8_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<int16_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<int32_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<int64_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<uint8_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<uint16_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<uint32_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, std::optional<uint64_t>& value) noexcept;
std::optional<std::string> numberFromFieldText(std::string_view fieldName, const std::string& text, double& value) noexcept;

} // namespace boxpp::detail
