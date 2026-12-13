#include "ledger/templates/chart/TemplateVersions.hpp"

#include "JournalTemplateRefValidator.hpp"
#include "ledger/core/Certain.hpp"

namespace ledger::chart
{

TemplateVersion version1() noexcept
{
  return certain(TemplateVersion::create(1), "template version 1");
}

JournalTemplateRef v1(const JournalTemplate id) noexcept
{
  return certain(JournalTemplateRefValidator::create({
                   .template_id      = id,
                   .template_version = version1(),
                 }),
                 "a template ref");
}

} // namespace ledger::chart
