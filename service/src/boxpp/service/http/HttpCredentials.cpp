#include <optional>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/http/UrlParamsReader.hpp>
#include <boxpp/service/http/HttpCredentials.hpp>

#include <string_view>

namespace boxpp
{

HttpCredential headerCredential(const HttpRequest& req, const std::string_view lowerCaseName) noexcept
{
  const std::optional<std::string_view> value = req.header(lowerCaseName);
  return {
    .value = value ? std::optional<std::string>(std::string(*value)) : std::nullopt,
    .where = "the " + std::string(lowerCaseName) + " header",
  };
}

HttpCredential queryCredential(const HttpRequest& req, const std::string_view name) noexcept
{
  const UrlParamsReader parameters(req.queryString());
  std::optional<std::string> value;
  const std::optional<std::string> missing = parameters.getStringField(name, value);
  return {
    .value = missing ? std::nullopt : value,
    .where = "the " + std::string(name) + " query parameter",
  };
}

HttpCredential bearerCredential(const HttpRequest& req) noexcept
{
  constexpr std::string_view scheme            = "Bearer ";
  const std::optional<std::string_view> header = req.header("authorization");
  const bool bearer                            = header && slice(*header, 0, scheme.size()) == scheme && header->size() > scheme.size();
  return {
    .value = bearer ? std::optional<std::string>(std::string(slice(*header, scheme.size()))) : std::nullopt,
    .where = "authorization: Bearer <credential>",
  };
}

} // namespace boxpp
