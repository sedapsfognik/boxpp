#pragma once

// The catalog is the data that gives the generic engine its meaning: owner types, ref types,
// link types, ledger account types (the chart of accounts) and journal entry templates, each a
// generated chart model (protocol/spec/models/chart). Template modules register what they need; the
// engine only checks journal entries against it. The ids are the spec's enums; the catalog says what
// each value means. Registering returns an error instead of throwing, and the catalog keeps every
// error it was given: a ledger refuses to post on a catalog that has any (errors()), and the service
// refuses to start.

#include "Account.hpp"
#include "AccountTypeDef.hpp"
#include "BalanceLinkDef.hpp"
#include "JournalTemplateRef.hpp"
#include "LinkTypeDef.hpp"
#include "OwnerTypeDef.hpp"
#include "RefTypeDef.hpp"
#include "TemplateDef.hpp"
#include "ledger/core/BalanceLink.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

class Catalog
{
public:
  // Each returns the error it recorded, or nullopt. A definition its model refused (a Result
  // without a value) is recorded as an error too.
  std::optional<std::string> addOwnerType(const OwnerTypeDef& definition) noexcept;
  std::optional<std::string> addRefType(const RefTypeDef& definition) noexcept;
  std::optional<std::string> addLinkType(const LinkTypeDef& definition) noexcept;
  std::optional<std::string> addAccountType(const AccountTypeDef& definition) noexcept;
  std::optional<std::string> addTemplate(const TemplateDef& definition) noexcept;
  std::optional<std::string> addBalanceLink(const BalanceLink& link) noexcept;
  std::optional<std::string> addOwnerType(const Result<OwnerTypeDef>& definition) noexcept;
  std::optional<std::string> addRefType(const Result<RefTypeDef>& definition) noexcept;
  std::optional<std::string> addLinkType(const Result<LinkTypeDef>& definition) noexcept;
  std::optional<std::string> addAccountType(const Result<AccountTypeDef>& definition) noexcept;
  std::optional<std::string> addTemplate(const Result<TemplateDef>& definition) noexcept;
  std::optional<std::string> addBalanceLink(const Result<BalanceLinkDef>& definition, BalanceLink::TargetMoneyConfig targetMoneyConfig) noexcept;

  // Adjustments a consumer may make at startup.
  std::optional<std::string> setTemplateEnabled(const JournalTemplateRef& ref, bool enabled) noexcept;
  std::optional<std::string> restrictReasons(const JournalTemplateRef& ref, const std::vector<UpdateBalanceReason>& reasons) noexcept;
  std::optional<std::string> restrictServices(const JournalTemplateRef& ref, const std::vector<ServiceName>& services) noexcept;

  // Every error registration hit; a catalog is usable only when there are none.
  const std::vector<std::string>& errors() const noexcept;
  bool ok() const noexcept;

  const OwnerTypeDef* ownerType(OwnerType id) const noexcept;
  const RefTypeDef* refType(RefType id) const noexcept;
  const LinkTypeDef* linkType(LinkType id) const noexcept;
  const AccountTypeDef* accountType(AccountType id) const noexcept;
  const TemplateDef* templateDef(const JournalTemplateRef& ref) const noexcept;

  const std::map<OwnerType, OwnerTypeDef>& ownerTypes() const noexcept;
  const std::map<RefType, RefTypeDef>& refTypes() const noexcept;
  const std::map<LinkType, LinkTypeDef>& linkTypes() const noexcept;
  const std::map<AccountType, AccountTypeDef>& accountTypes() const noexcept;
  const std::map<JournalTemplateRef, TemplateDef>& templates() const noexcept;
  const std::vector<BalanceLink>& balanceLinks() const noexcept;

  // Shape check of an account against its type (invariant I10): an owner id where the owner type
  // has ids (0 where it has none), a ref where the type takes one (empty where it doesn't). Returns
  // an error message or nullopt.
  std::optional<std::string> checkAccountShape(const Account& account) const noexcept;

private:
  std::optional<std::string> fail(std::string error) noexcept;
  // The template's definition changed by `change` (its Fields), validated again.
  std::optional<std::string> changeTemplate(const JournalTemplateRef& ref, const std::function<void(TemplateDef::Fields&)>& change) noexcept;

  std::map<OwnerType, OwnerTypeDef> ownerTypes_;
  std::map<RefType, RefTypeDef> refTypes_;
  std::map<LinkType, LinkTypeDef> linkTypes_;
  std::map<AccountType, AccountTypeDef> accountTypes_;
  std::map<JournalTemplateRef, TemplateDef> templates_;
  std::vector<BalanceLink> balanceLinks_;
  std::vector<std::string> errors_;
};

} // namespace ledger
