#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/chron/detail/CronField.hpp>
#include <boxpp/service/chron/detail/CronText.hpp>

#include <string_view>

namespace boxpp::detail
{

namespace
{

std::optional<std::int32_t> numberIn(const std::string_view text) noexcept
{
  return numberFromText<std::int32_t>(trimmedCronText(text));
}

CronField failed(std::string error) noexcept
{
  return CronField{
    .allowed    = 0,
    .restricted = false,
    .error      = std::move(error),
  };
}

} // namespace

CronField CronField::parse(const std::string_view text, const std::int32_t lowest, const std::int32_t highest, const bool isDayOfWeek) noexcept
{
  const std::string_view field = trimmedCronText(text);
  if (field.empty())
  {
    return failed("empty cron field");
  }

  std::uint64_t allowed = 0;
  for (const std::string_view element : splitCronText(field, ','))
  {
    if (element.empty())
    {
      return failed("empty cron list element");
    }

    const std::uint64_t slash              = element.find('/');
    const bool hasStep                     = slash != std::string_view::npos;
    const std::string_view range           = hasStep ? trimmedCronText(slice(element, 0, slash)) : element;
    const std::optional<std::int32_t> step = hasStep ? numberIn(slice(element, slash + 1)) : std::optional<std::int32_t>(1);
    if (!step || *step <= 0)
    {
      return failed("cron step must be a positive number in '" + std::string(element) + "'");
    }

    const std::uint64_t dash                = range.find('-');
    const bool isRange                      = dash != std::string_view::npos;
    const std::optional<std::int32_t> first = range == "*" ? std::optional<std::int32_t>(lowest) : numberIn(isRange ? slice(range, 0, dash) : range);

    // A bare value with a step (a/n) runs from a to the top of the range.
    const std::optional<std::int32_t> last = range == "*" || (!isRange && hasStep) ? std::optional<std::int32_t>(highest)
                                             : !isRange                            ? first
                                                                                   : numberIn(slice(range, dash + 1));

    if (!first || !last)
    {
      return failed("'" + std::string(element) + "' is not a number, a range or *");
    }

    const std::int32_t from = (isDayOfWeek && *first == 7) ? 0 : *first;
    const std::int32_t to   = (isDayOfWeek && *last == 7) ? 0 : *last;
    if (from < lowest || to > highest)
    {
      return failed("cron value out of range [" + std::to_string(lowest) + "," + std::to_string(highest) + "] in '" + std::string(element) + "'");
    }

    if (from > to)
    {
      return failed("cron range start greater than end in '" + std::string(element) + "'");
    }

    for (std::int32_t value = from; value <= to; value += *step)
    {
      allowed |= (std::uint64_t{1} << value);
    }
  }

  return CronField{
    .allowed    = allowed,
    .restricted = field != "*",
    .error      = std::nullopt,
  };
}

bool CronField::allows(const std::int32_t value) const noexcept
{
  return (allowed & (std::uint64_t{1} << value)) != 0;
}

} // namespace boxpp::detail
