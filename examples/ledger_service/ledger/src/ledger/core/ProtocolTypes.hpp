#pragma once

// The protocol's enums and strong types (protocol/spec/enums, protocol/spec/types, namespace
// ledger_api) by the names the ledger uses: one using-declaration each, so the ledger and the
// service name them `ledger::AccountType`, `ledger::PositiveCents`, … The generated models are in the
// global namespace already (Account, TransferLine, PostingOutcome, …) and need no name here.

#include "generated/cpp/enums/AccountRefType.hpp"
#include "generated/cpp/enums/AccountRefTypeConversions.hpp"
#include "generated/cpp/enums/AccountStatus.hpp"
#include "generated/cpp/enums/AccountStatusConversions.hpp"
#include "generated/cpp/enums/AccountType.hpp"
#include "generated/cpp/enums/AccountTypeConversions.hpp"
#include "generated/cpp/enums/CasinoBonusState.hpp"
#include "generated/cpp/enums/CasinoBonusStateConversions.hpp"
#include "generated/cpp/enums/Currency.hpp"
#include "generated/cpp/enums/CurrencyConversions.hpp"
#include "generated/cpp/enums/LedgerOperation.hpp"
#include "generated/cpp/enums/LedgerOperationConversions.hpp"
#include "generated/cpp/enums/LinkType.hpp"
#include "generated/cpp/enums/LinkTypeConversions.hpp"
#include "generated/cpp/enums/MoneyType.hpp"
#include "generated/cpp/enums/MoneyTypeConversions.hpp"
#include "generated/cpp/enums/OwnerType.hpp"
#include "generated/cpp/enums/OwnerTypeConversions.hpp"
#include "generated/cpp/enums/PaymentProvider.hpp"
#include "generated/cpp/enums/PaymentProviderConversions.hpp"
#include "generated/cpp/enums/PostingResult.hpp"
#include "generated/cpp/enums/PostingResultConversions.hpp"
#include "generated/cpp/enums/StorageFault.hpp"
#include "generated/cpp/enums/StorageFaultConversions.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/enums/UpdateBalanceReasonConversions.hpp"
#include "generated/cpp/types/AccountId.hpp"
#include "generated/cpp/types/AccountRef.hpp"
#include "generated/cpp/types/Actor.hpp"
#include "generated/cpp/types/AggregatorId.hpp"
#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "generated/cpp/types/Comment.hpp"
#include "generated/cpp/types/CountryCode.hpp"
#include "generated/cpp/types/ExternalRefId.hpp"
#include "generated/cpp/types/GroupRef.hpp"
#include "generated/cpp/types/IdempotencyKey.hpp"
#include "generated/cpp/types/JournalEntryId.hpp"
#include "generated/cpp/types/LedgerOperationVersion.hpp"
#include "generated/cpp/types/LinkRef.hpp"
#include "generated/cpp/types/Message.hpp"
#include "generated/cpp/types/NonZeroCents.hpp"
#include "generated/cpp/types/OwnerId.hpp"
#include "generated/cpp/types/PlayerId.hpp"
#include "generated/cpp/types/PositiveCents.hpp"
#include "generated/cpp/types/Refusal.hpp"
#include "generated/cpp/types/Seq.hpp"
#include "generated/cpp/types/ServiceName.hpp"
#include "generated/cpp/types/TransferId.hpp"

namespace ledger
{

// Enums.
using ledger_api::AccountRefType;      // what an account's ref names (game session, bonus, shard, ...)
using ledger_api::AccountStatus;       // whether an account takes postings (open, closed)
using ledger_api::AccountType;         // the chart of accounts (player_available, house_rake, ...)
using ledger_api::CasinoBonusState;    // a casino bonus's state on the locked balances
using ledger_api::Currency;            // ISO 4217 numeric code, or the ledger's own for chips and coins
using ledger_api::LedgerOperation;     // the posting rule (deposit_approved, hand_settled, ...)
using ledger_api::LinkType;            // what a journal entry link points at (payment tx, game round, ...)
using ledger_api::MoneyType;           // real, play, chips, and the ledger's non-cash money types
using ledger_api::OwnerType;           // player, house, external, pool
using ledger_api::PaymentProvider;     // a payment provider, the counterparty of its clearing account
using ledger_api::PostingResult;       // what a posting did
using ledger_api::StorageFault;        // why a storage call failed
using ledger_api::UpdateBalanceReason; // the platform's reason: stored, validated per operation

// Strong types.
using ledger_api::AccountId;
using ledger_api::AccountRef;
using ledger_api::Actor;
using ledger_api::AggregatorId;
using ledger_api::Cents;
using ledger_api::CentsOrZero;
using ledger_api::Comment;
using ledger_api::CountryCode;
using ledger_api::ExternalRefId;
using ledger_api::GroupRef;
using ledger_api::IdempotencyKey;
using ledger_api::JournalEntryId;
using ledger_api::LedgerOperationVersion;
using ledger_api::LinkRef;
using ledger_api::Message; // words for people: a storage failure, a reconciliation finding
using ledger_api::NonZeroCents;
using ledger_api::OwnerId;
using ledger_api::PlayerId;
using ledger_api::PositiveCents;
using ledger_api::Refusal; // why an operation was refused
using ledger_api::Seq;
using ledger_api::ServiceName;
using ledger_api::TransferId;

} // namespace ledger
