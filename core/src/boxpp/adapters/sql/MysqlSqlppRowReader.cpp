#include <variant>

#include <boxpp/adapters/sql/MysqlSqlppRowReader.hpp>

#include <type_traits>

namespace boxpp
{

std::optional<bool> MysqlSqlppRowReader::booleanOf(const ScalarValue& value) noexcept
{
  return std::visit(
    [](const auto& stored) -> std::optional<bool>
    {
      using Stored = std::decay_t<decltype(stored)>;
      if constexpr (std::is_same_v<Stored, bool>)
      {
        return stored;
      }
      else if constexpr (std::is_integral_v<Stored>)
      {
        if (stored == 0)
        {
          return false;
        }

        if (stored == 1)
        {
          return true;
        }

        return std::nullopt;
      }
      else
      {
        return std::nullopt;
      }
    },
    value);
}

std::string_view MysqlSqlppRowReader::getMimeType() const noexcept
{
  return "application/x-mysql-row";
}

std::optional<std::string> MysqlSqlppRowReader::isBoolField(const std::string_view fieldName) const noexcept
{
  const ScalarValue* scalar = findScalar(fieldName);
  if (!scalar)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }

  if (!booleanOf(*scalar))
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean (expected a boolean or a TINYINT(1) holding 0 or 1)";
  }

  return std::nullopt;
}

std::optional<std::string> MysqlSqlppRowReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const ScalarValue* scalar = findScalar(fieldName);
  if (!scalar)
  {
    value = std::nullopt;
    return std::nullopt;
  }

  if (const std::optional<bool> flag = booleanOf(*scalar))
  {
    value = *flag;
    return std::nullopt;
  }

  return "Field '" + std::string(fieldName) + "' is not a boolean (expected a boolean or a TINYINT(1) holding 0 or 1)";
}

} // namespace boxpp
