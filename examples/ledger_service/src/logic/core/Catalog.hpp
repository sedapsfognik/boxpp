#pragma once

// The catalog is the data that gives the generic engine its meaning: owner types, account ref types,
// link types, ledger account types (the chart of accounts) and operations, each a
// generated chart model (protocol/spec/models/chart). Operation modules register what they need; the
// engine only checks journal entries against it. The ids are the spec's enums; the catalog says what
// each value means. Registering returns an error instead of throwing, and the catalog keeps every
// error it was given: a ledger refuses to post on a catalog that has any (errors()), and the service
// refuses to start.

#include "Account.hpp"
#include "AccountRefTypeDef.hpp"
#include "AccountTypeDef.hpp"
#include "BalanceLinkDef.hpp"
#include "LedgerOperationDef.hpp"
#include "LedgerOperationRef.hpp"
#include "LinkTypeDef.hpp"
#include "OwnerTypeDef.hpp"
#include "TransferLine.hpp"
#include "logic/core/BalanceLink.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/Result.hpp"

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
  std::optional<std::string> addAccountRefType(const AccountRefTypeDef& definition) noexcept;
  std::optional<std::string> addLinkType(const LinkTypeDef& definition) noexcept;
  std::optional<std::string> addAccountType(const AccountTypeDef& definition) noexcept;
  std::optional<std::string> addOperation(const LedgerOperationDef& definition) noexcept;
  std::optional<std::string> addBalanceLink(const BalanceLink& link) noexcept;
  std::optional<std::string> addOwnerType(const Result<OwnerTypeDef>& definition) noexcept;
  std::optional<std::string> addAccountRefType(const Result<AccountRefTypeDef>& definition) noexcept;
  std::optional<std::string> addLinkType(const Result<LinkTypeDef>& definition) noexcept;
  std::optional<std::string> addAccountType(const Result<AccountTypeDef>& definition) noexcept;
  std::optional<std::string> addOperation(const Result<LedgerOperationDef>& definition) noexcept;
  std::optional<std::string> addBalanceLink(const Result<BalanceLinkDef>& definition, BalanceLink::TargetMoneyConfig targetMoneyConfig) noexcept;

  // Adjustments a consumer may make at startup.
  std::optional<std::string> setOperationEnabled(const LedgerOperationRef& ref, bool enabled) noexcept;
  std::optional<std::string> restrictReasons(const LedgerOperationRef& ref, const std::vector<UpdateBalanceReason>& reasons) noexcept;
  std::optional<std::string> restrictServices(const LedgerOperationRef& ref, const std::vector<ServiceName>& services) noexcept;

  // Every error registration hit; a catalog is usable only when there are none.
  const std::vector<std::string>& getErrors() const noexcept;
  bool ok() const noexcept;

  const OwnerTypeDef* getOwnerType(OwnerType id) const noexcept;
  const AccountRefTypeDef* getAccountRefType(AccountRefType id) const noexcept;
  const LinkTypeDef* getLinkType(LinkType id) const noexcept;
  const AccountTypeDef* getAccountType(AccountType id) const noexcept;
  const LedgerOperationDef* getOperationDef(const LedgerOperationRef& ref) const noexcept;

  const std::map<OwnerType, OwnerTypeDef>& getOwnerTypes() const noexcept;
  const std::map<AccountRefType, AccountRefTypeDef>& getAccountRefTypes() const noexcept;
  const std::map<LinkType, LinkTypeDef>& getLinkTypes() const noexcept;
  const std::map<AccountType, AccountTypeDef>& getAccountTypes() const noexcept;
  const std::map<LedgerOperationRef, LedgerOperationDef>& getOperations() const noexcept;
  const std::vector<BalanceLink>& getBalanceLinks() const noexcept;

  // Shape check of an account against its type (invariant I10): an owner id where the owner type
  // has ids (0 where it has none), a ref where the type takes one (empty where it doesn't). Returns
  // an error message or nullopt.
  std::optional<std::string> checkAccountShape(const Account& account) const noexcept;

  // A journal entry against the chart, before any I/O: its operation (known, enabled, the reason and
  // the posting `service` allowed, actor and comment where it requires them), its links' types (known,
  // no duplicate), something to post, and every transfer and account it declares. What a type or a
  // model says (an amount above 0, an idempotency key's length, an actor that isn't empty) the
  // generated models already checked when the draft was built. Returns an error or nullopt.
  // `reversal` skips the reason check and reads the flows backwards (a reversal mirrors a journal
  // entry that was already checked).
  std::optional<std::string> check(const JournalEntrySpec& spec, const ServiceName& service, bool reversal = false) const noexcept;

  // One transfer: two different accounts in one money config, each the shape of its type, on a flow
  // the operation allows (reversed for a reversal).
  std::optional<std::string> checkTransfer(const LedgerOperationDef& definition, const TransferLine& transfer, bool reversal = false) const noexcept;

  // What an operation allows: a transfer between two account types (`flows`), a reason (`reasons`,
  // empty: any), a posting service (`services`, empty: any).
  static bool allowsFlow(const LedgerOperationDef& definition, AccountType from, AccountType to) noexcept;
  static bool allowsReason(const LedgerOperationDef& definition, UpdateBalanceReason reason) noexcept;
  static bool allowsService(const LedgerOperationDef& definition, const ServiceName& service) noexcept;

private:
  std::optional<std::string> fail(std::string error) noexcept;
  // The operation's definition changed by `change` (its Fields), validated again.
  std::optional<std::string> changeOperation(const LedgerOperationRef& ref, const std::function<void(LedgerOperationDef::Fields&)>& change) noexcept;

  std::map<OwnerType, OwnerTypeDef> ownerTypes_;
  std::map<AccountRefType, AccountRefTypeDef> accountRefTypes_;
  std::map<LinkType, LinkTypeDef> linkTypes_;
  std::map<AccountType, AccountTypeDef> accountTypes_;
  std::map<LedgerOperationRef, LedgerOperationDef> operations_;
  std::vector<BalanceLink> balanceLinks_;
  std::vector<std::string> errors_;
};

} // namespace ledger
