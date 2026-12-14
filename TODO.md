# TODO — ideas, not decisions

Ideas collected for later. Nothing here is decided or designed: an item becomes work
only after its design is agreed (see "Design first" in `CLAUDE.md`).

## Ideas

- Try different HTTP servers (Pistache alternatives)
- Inject static C++ checks (beyond the naming check)
- Rethink container logging
- Parsing pipelines in the spec, like `base64::json::Model`
- Rate limiting
- Rethink operations naming
- Several names per field: the current one plus deprecated ones, all accepted on read
- Endpoint versioning
- Alert system
- Rethink performance
- Extract common utility functions to utils
- Implement RBAC (role-based access control)
- An automatic `/doc` path on every HTTP server: HTML generated from the service spec (endpoints,
  models, examples) where the API can be tried out, like the ledger's examples but live

## From dlval (still open)

- `trim`: an opt-in per-field transform, the same across every reader (space-separated
  text, form data, JSON)
- Models in a C++ namespace (generated model classes are global; only enums take
  `--namespace`)
- Fields a model doesn't declare: decide (today they're silently ignored)
- Field names in mixed naming conventions
- A reader for command-line arguments (settings come only from a JSON file)
- The DB connection id in `debug_data` (the thread id is there)

## Found while working (Dec 2026)

- WebSocket envelope through a generated model; keep the "reply with what could be
  read" contract
- RapidJSON configuration: five tests write an `nlohmann::json` through the registry
  themselves and fail there (the registry now refuses a writer for another JSON type
  instead of casting it, which used to crash): `DerivedModelsTest.WritesInheritedAndOwnFields`,
  `TypedRecordTest.WritesWireValues`, three `MessageFamiliesTest`
- Pistache never answers a request whose header holds invalid UTF-8
- Header/form readers copy the request's cached maps; could refer to them
- Run `boxpp-tidy` in CI
- A unit test for `debug_data` (its key was renamed silently once)
- Split the heavy sqlpp11 test files (8–17 s each)
