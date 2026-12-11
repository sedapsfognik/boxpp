#pragma once

// The catalog is the data that gives the generic engine its meaning: owner types, ref types,
// link types, ledger account types (the chart of accounts) and journal entry templates.
// Template modules register what they need; the engine only checks specs against it. The ids are
// the spec's enums; the catalog says what each value means. Registering returns an error instead of
// throwing, and the catalog keeps every error it was given: a ledger refuses to post on a catalog
// that has any (errors()), and the service refuses to start.

#include "ledger/core/types.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ledger
{

struct OwnerTypeDef
{
  OwnerType id{};
  std::string code;
  bool hasOwnerId = false; // player: true (owner = player id); house/external: false (owner = 0)
};

struct RefTypeDef
{
  RefType id{};
  std::string code;
};

struct LinkTypeDef
{
  LinkType id{};
  std::string code;
};

struct AccountTypeDef
{
  AccountType id{};
  std::string code;
  OwnerType ownerType{};
  std::optional<RefType> refType = std::nullopt; // nullopt: the type takes no ref
  bool allowNegative             = false;
  std::string notes              = {};
};

// Invariant I11: two account types whose balances move in a fixed ratio across units. For every
// unit U holding `source` accounts: Σ source(U) x ratio + Σ target(targetUnit(U)) == 0, and a
// target unit with no source holds 0. Example: rake points issued (-Σ issuer) == house_rake x 10^6.
struct BalanceLinkDef
{
  std::string name;
  AccountType source{};
  AccountType target{};
  Amount ratio = 1;
  std::function<std::optional<Unit>(const Unit&)> targetUnit; // the target's unit for a source unit
};

// A journal entry template: the unit of design, code and test. Every entry names the template
// (and version) that produced it, and the engine checks each transfer against `flows`.

struct TemplateDef
{
  TemplateRef ref;
  std::string code;
  std::set<std::pair<AccountType, AccountType>> flows = {};    // allowed (from type, to type)
  std::set<UpdateBalanceReason> reasons               = {};    // empty: any reason
  std::set<std::string> services                      = {};    // empty: any posting service
  bool requiresActor                                  = false; // actor and comment mandatory (manual operations)
  bool enabled                                        = true;  // kill switch (Appendix B, B3)
};

class Catalog
{
public:
  // Each returns the error it recorded, or nullopt.
  std::optional<std::string> addOwnerType(OwnerTypeDef def) noexcept;
  std::optional<std::string> addRefType(RefTypeDef def) noexcept;
  std::optional<std::string> addLinkType(LinkTypeDef def) noexcept;
  std::optional<std::string> addAccountType(AccountTypeDef def) noexcept;
  std::optional<std::string> addTemplate(TemplateDef def) noexcept;
  std::optional<std::string> addBalanceLink(BalanceLinkDef def) noexcept;

  // Adjustments a consumer may make at startup.
  std::optional<std::string> setTemplateEnabled(TemplateRef ref, bool enabled) noexcept;
  std::optional<std::string> restrictReasons(TemplateRef ref, std::set<UpdateBalanceReason> reasons) noexcept;
  std::optional<std::string> restrictServices(TemplateRef ref, std::set<std::string> services) noexcept;

  // Every error registration hit; a catalog is usable only when there are none.
  const std::vector<std::string>& errors() const noexcept;
  bool ok() const noexcept;

  const OwnerTypeDef* ownerType(OwnerType id) const noexcept;
  const RefTypeDef* refType(RefType id) const noexcept;
  const LinkTypeDef* linkType(LinkType id) const noexcept;
  const AccountTypeDef* accountType(AccountType id) const noexcept;
  const AccountTypeDef* accountTypeByCode(const std::string& code) const noexcept;
  const TemplateDef* templ(TemplateRef ref) const noexcept;

  const std::map<OwnerType, OwnerTypeDef>& ownerTypes() const noexcept;
  const std::map<RefType, RefTypeDef>& refTypes() const noexcept;
  const std::map<LinkType, LinkTypeDef>& linkTypes() const noexcept;
  const std::map<AccountType, AccountTypeDef>& accountTypes() const noexcept;
  const std::map<TemplateRef, TemplateDef>& templates() const noexcept;
  const std::vector<BalanceLinkDef>& balanceLinks() const noexcept;

  // Shape check of a key against its type (invariant I10). Returns an error message or nullopt.
  std::optional<std::string> checkKeyShape(const AccountKey& key) const noexcept;

private:
  std::optional<std::string> fail(std::string error) noexcept;
  TemplateDef* mutableTemplate(TemplateRef ref) noexcept;

  std::map<OwnerType, OwnerTypeDef> ownerTypes_;
  std::map<RefType, RefTypeDef> refTypes_;
  std::map<LinkType, LinkTypeDef> linkTypes_;
  std::map<AccountType, AccountTypeDef> accountTypes_;
  std::map<TemplateRef, TemplateDef> templates_;
  std::vector<BalanceLinkDef> balanceLinks_;
  std::vector<std::string> errors_;
};

} // namespace ledger
