#include <variant>

#include <boxpp/adapters/mysql/sqlpp/mysql_sqlpp_row_reader.hpp>

#include <type_traits>

namespace boxpp
{

namespace
{

// MySQL BOOL/BOOLEAN is TINYINT(1): a bool, or an integer holding exactly 0 or 1.
// Returns nullopt for any other value or type.
template<typename Variant>
std::optional<bool> mysqlBool(const Variant& v) noexcept
{
  return std::visit(
    [](const auto& x) -> std::optional<bool>
    {
      using T = std::decay_t<decltype(x)>;
      if constexpr (std::is_same_v<T, bool>)
      {
        return x;
      }
      else if constexpr (std::is_integral_v<T>)
      {
        if (x == 0)
        {
          return false;
        }
        if (x == 1)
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
    v);
}

} // namespace

std::string_view MysqlSqlppRowReader::getMimeType() const noexcept
{
  return "application/x-mysql-row";
}

std::optional<std::string> MysqlSqlppRowReader::isBoolField(const std::string_view fieldName) const noexcept
{
  const auto* scalar = findScalar(fieldName);
  if (!scalar)
  {
    return "Field '" + std::string(fieldName) + "' not found";
  }
  if (!mysqlBool(*scalar))
  {
    return "Field '" + std::string(fieldName) + "' is not a boolean (expected a boolean or a TINYINT(1) holding 0 or 1)";
  }
  return std::nullopt;
}

std::optional<std::string> MysqlSqlppRowReader::getBoolField(const std::string_view fieldName, std::optional<bool>& value) const noexcept
{
  const auto* scalar = findScalar(fieldName);
  if (!scalar)
  {
    value = std::nullopt;
    return std::nullopt;
  }
  if (const auto b = mysqlBool(*scalar))
  {
    value = *b;
    return std::nullopt;
  }
  return "Field '" + std::string(fieldName) + "' is not a boolean (expected a boolean or a TINYINT(1) holding 0 or 1)";
}

} // namespace boxpp
