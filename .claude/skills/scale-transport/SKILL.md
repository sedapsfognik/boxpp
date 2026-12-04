---
name: scale-transport
description: Bring a boxpp transport (or a new one) onto the named-resource and message-family pattern - resource name in the spec key, message types as model families, transport details only in the service spec - from design through generator, runtime, demo, tests, docs and a live test. Use when the user asks to "scale the same" pattern to a transport, or to add a transport or a new kind of endpoint key.
---

# Scale the resource and family pattern to a transport

The pattern is in `.claude/rules/spec-dialect.md` ("Decided" and the per-transport
sections). It has been applied to WebSocket, Telegram, RabbitMQ and HTTP; read
how the closest one was done before designing.

## 1. Design first, then stop

Write a short design for the user and **wait for approval**. It answers:

- **The key.** `<transport>/<resource>/…`, with the resource always written out.
  What does each segment mean? Which old forms are rejected, and with what message?
- **Discriminator.** Does the transport need a family? (HTTP doesn't: method and
  path tell endpoints apart.) Which field, with the type left to the owner?
  One family per what (server, bot, queue)? What happens with one message only?
- **Transport details.** Where do addresses, routing keys, exchanges, commands
  and menus live? In the service spec or the model's const, **never** as
  transport config in a model.
- **Runtime.** The handler macro and its result type, the dispatch (generated
  table plus lookup), errors on the wire, and what's logged.
- **Generated names.** The endpoint header and handler file name, and the
  accessors.
- **Clients.** Which client generators are affected.

Don't settle open choices yourself (the field type, a value that may change);
put them to the user.

## 2. Implement

1. `tools/service_code_generator.py`: a `_collect_<transport>_operations` that
   validates the key with clear `ValueError`s, uses `message_types()` for families
   and `resolve()` for resource names, and generates the endpoint headers.
   Shared parsing goes in a `boxpp_*.py` module.
2. Update the client generators and `service_headers_code_generator.py` if they
   read the key. Update `cmake/BoxppCodegen.cmake` if a scan or `DEPENDS` changes.
3. Runtime in `service/include/boxpp/service/<Transport>Routes.hpp` plus a small
   pure-logic header (dispatch, parsing) that can be unit-tested. Wire it into
   `BaseService::start()`/`stop()` in the existing order.
4. Remove the old macro and the old key form. Don't keep fallbacks.

## 3. Prove it

1. Python tests in `core/tests/tools/test_boxpp_resources.py`: the happy path,
   then every rejected form and family rule (`assertRaisesRegex`).
2. C++ tests in `core/tests/service/test_<piece>.cpp` for the pure logic. Add
   fixtures in `core/tests/spec/` if models changed.
3. Demo: at least two resources of the kind, each with its own family. Change
   the spec, models, handlers, settings example and Terraform as needed.
4. The Docker build is green, and the live test passes for every case, errors
   included (`run-demo` skill).

## 4. Document

- `.claude/rules/spec-dialect.md`: the key, and any new owner decisions under
  "Decided".
- `.claude/rules/service-runtime.md`: the handler table, plus start/stop if they
  changed.
- `.claude/rules/codegen.md` and `testing.md` if their maps changed.
- `README.md`: the transport's section.

Commit and push only when the user asks.
