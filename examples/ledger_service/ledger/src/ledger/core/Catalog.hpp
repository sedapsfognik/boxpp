#pragma once

// The catalog is the data that gives the generic engine its meaning: owner types, ref types,
// link types, ledger account types (the chart of accounts) and journal entry templates, each a
// generated chart model (protocol/spec/models/chart). Template modules register what they need; the
// engine only checks journal entries against it. The ids are the spec's enums; the catalog says what
// each value means. Registering returns an error instead of throwing, and the catalog keeps every
// error it was given: a ledger refuses to post on a catalog that has any (errors()), and the service
// refuses to start.

#include "AccountFlow.hpp"
#include "AccountTypeDef.hpp"
#include "BalanceLinkDef.hpp"
#include "JournalTemplateRef.hpp"
#include "LinkTypeDef.hpp"
#include "OwnerTypeDef.hpp"
#include "RefTypeDef.hpp"
#include "TemplateDef.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "ledger/core/Errors.hpp"
#include "ledger/core/Types.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

using ledger_api::ServiceName;

// The target money config of a balance link for a source money config; nullopt when the source has
// none.
using TargetMoneyConfig = std::function<std::optional<MoneyConfig>(const MoneyConfig&)>;

// Invariant I11: the chart's BalanceLinkDef (two account types whose balances move in a fixed ratio
// across money configs: for every money config M holding `source` accounts, Σ source(M) x ratio +
// Σ target(targetMoneyConfig(M)) == 0, and a target money config with no source holds 0), and the
// money config mapping a model can't hold. Example: rake points issued (-Σ issuer) == house_rake x 10^6.
struct BalanceLink : BalanceLinkDef
{
  TargetMoneyConfig targetMoneyConfig = nullptr;

  BalanceLink(BalanceLinkDef def, TargetMoneyConfig target) noexcept : BalanceLinkDef(std::move(def)), targetMoneyConfig(std::move(target))
  {
  }
};

// What a template allows: a transfer between two account types (`flows`), a reason (`reasons`,
// empty: any), a posting service (`services`, empty: any).
bool allowsFlow(const TemplateDef& templ, AccountType from, AccountType to) noexcept;
bool allowsReason(const TemplateDef& templ, UpdateBalanceReason reason) noexcept;
bool allowsService(const TemplateDef& templ, const ServiceName& service) noexcept;

class Catalog
{
public:
  // Each returns the error it recorded, or nullopt. A definition its model refused (a Result
  // without a value) is recorded as an error too.
  std::optional<std::string> addOwnerType(const OwnerTypeDef& def) noexcept;
  std::optional<std::string> addRefType(const RefTypeDef& def) noexcept;
  std::optional<std::string> addLinkType(const LinkTypeDef& def) noexcept;
  std::optional<std::string> addAccountType(const AccountTypeDef& def) noexcept;
  std::optional<std::string> addTemplate(const TemplateDef& def) noexcept;
  std::optional<std::string> addBalanceLink(const BalanceLink& link) noexcept;
  std::optional<std::string> addOwnerType(const Result<OwnerTypeDef>& def) noexcept;
  std::optional<std::string> addRefType(const Result<RefTypeDef>& def) noexcept;
  std::optional<std::string> addLinkType(const Result<LinkTypeDef>& def) noexcept;
  std::optional<std::string> addAccountType(const Result<AccountTypeDef>& def) noexcept;
  std::optional<std::string> addTemplate(const Result<TemplateDef>& def) noexcept;
  std::optional<std::string> addBalanceLink(const Result<BalanceLinkDef>& def, TargetMoneyConfig targetMoneyConfig) noexcept;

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
  const TemplateDef* templ(const JournalTemplateRef& ref) const noexcept;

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
