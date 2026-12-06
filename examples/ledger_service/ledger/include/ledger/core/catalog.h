#pragma once

// The catalog is the data that gives the generic engine its meaning: owner kinds, ref kinds,
// link kinds, ledger account types (the chart of accounts) and journal entry templates.
// Template modules register what they need; the engine only checks specs against it.

#include "ledger/core/types.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ledger
{

struct OwnerKindDef
{
  OwnerKindId id = 0;
  std::string code;
  bool hasOwnerId = false; // player: true (owner = player id); house/external: false (owner = 0)
};

struct RefKindDef
{
  RefKindId id = 0;
  std::string code;
};

struct LinkKindDef
{
  LinkKindId id = 0;
  std::string code;
};

struct AccountTypeDef
{
  AccountTypeId id = 0;
  std::string code;
  OwnerKindId ownerKind = 0;
  std::optional<RefKindId> refKind; // nullopt: the type takes no ref
  bool allowNegative = false;
  std::string notes;
};

// A journal entry template: the unit of design, code and test. Every entry names the template
// (and version) that produced it, and the engine checks each transfer against `flows`.
// Invariant I11: two account types whose balances move in a fixed ratio across units. For every
// unit U holding `source` accounts: Σ source(U) x ratio + Σ target(targetUnit(U)) == 0, and a
// target unit with no source holds 0. Example: rake points issued (-Σ issuer) == house_rake x 10^6.
struct BalanceLinkDef
{
  std::string name;
  AccountTypeId source = 0;
  AccountTypeId target = 0;
  Amount ratio         = 1;
  MoneyType targetBase = 0; // targetUnit(U) = { targetBase + U.moneyType, U.currency }; U.moneyType < 100
};

struct TemplateDef
{
  TemplateRef ref;
  std::string code;
  std::set<std::pair<AccountTypeId, AccountTypeId>> flows; // allowed (from type, to type)
  std::set<ReasonCode> reasons;                            // empty: any reason code
  std::set<std::string> services;                          // empty: any posting service
  bool requiresActor = false;                              // actor and comment mandatory (manual operations)
  bool enabled       = true;                               // kill switch (Appendix B, B3)
};

class Catalog
{
public:
  void addOwnerKind(OwnerKindDef def);
  void addRefKind(RefKindDef def);
  void addLinkKind(LinkKindDef def);
  void addAccountType(AccountTypeDef def);
  void addTemplate(TemplateDef def);

  // Adjustments a consumer may make at startup.
  void setTemplateEnabled(TemplateRef ref, bool enabled);
  void restrictReasons(TemplateRef ref, std::set<ReasonCode> reasons);
  void restrictServices(TemplateRef ref, std::set<std::string> services);
  void addBalanceLink(BalanceLinkDef def);

  const OwnerKindDef* ownerKind(OwnerKindId id) const;
  const RefKindDef* refKind(RefKindId id) const;
  const LinkKindDef* linkKind(LinkKindId id) const;
  const AccountTypeDef* accountType(AccountTypeId id) const;
  const AccountTypeDef* accountTypeByCode(const std::string& code) const;
  const TemplateDef* templ(TemplateRef ref) const;

  const std::map<OwnerKindId, OwnerKindDef>& ownerKinds() const;
  const std::map<RefKindId, RefKindDef>& refKinds() const;
  const std::map<LinkKindId, LinkKindDef>& linkKinds() const;
  const std::map<AccountTypeId, AccountTypeDef>& accountTypes() const;
  const std::map<TemplateRef, TemplateDef>& templates() const;
  const std::vector<BalanceLinkDef>& balanceLinks() const;

  // Shape check of a key against its type (invariant I10). Returns an error message or nullopt.
  std::optional<std::string> checkKeyShape(const AccountKey& key) const;

private:
  TemplateDef& mutableTemplate(TemplateRef ref);

  std::map<OwnerKindId, OwnerKindDef> ownerKinds_;
  std::map<RefKindId, RefKindDef> refKinds_;
  std::map<LinkKindId, LinkKindDef> linkKinds_;
  std::map<AccountTypeId, AccountTypeDef> accountTypes_;
  std::map<TemplateRef, TemplateDef> templates_;
  std::vector<BalanceLinkDef> balanceLinks_;
};

} // namespace ledger
