#include "ledger/templates/chart/TemplateVersions.hpp"

#include "JournalTemplateRefValidator.hpp"
#include "ledger/core/ExpectValid.hpp"

namespace ledger::chart
{

TemplateVersion version1() noexcept
{
  return expectValid(TemplateVersion::create(1), "template version 1");
}

JournalTemplateRef version1Of(const JournalTemplate id) noexcept
{
  return expectValid(JournalTemplateRefValidator::create({
                       .template_id      = id,
                       .template_version = version1(),
                     }),
                     "a template ref");
}

} // namespace ledger::chart
