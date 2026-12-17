#pragma once

// The storage port. The engine (engine/Ledger.hpp) implements the posting algorithm once, on top of
// it; storage/PostgresStorage.hpp implements it (the tests' tests/support/MemoryStorage.hpp too, the oracle). A storage reads
// committed data (StorageReader) and opens transactions (StorageTx). No call throws: each returns its
// value or a boxpp::StorageError (core/boxpp::StorageResult.hpp).
//
// The ledger's one door to its data: everything the engine, the reconciler and the service read or
// write goes through StorageReader and StorageTx, and nothing outside storage/ sees SQL, a table or a
// connection. Everything that goes in or comes out is a generated model (protocol/spec/models: the
// storage's own `…Data`, and Account / JournalEntryLink to look rows up) or a strong type (an id, a
// seq), by value; the startup catalog check's differences are the one exception, lines of text.

#include "storage/engine/StorageReader.hpp"
#include "storage/engine/StorageTx.hpp"

#include <memory>

#include <boxpp/service/storage/StorageResult.hpp>

namespace ledger
{

class Storage : public StorageReader
{
public:
  // A new transaction owned by the ledger, or why none could be opened.
  virtual boxpp::StorageResult<std::unique_ptr<StorageTx>> begin() noexcept = 0;
};

} // namespace ledger
