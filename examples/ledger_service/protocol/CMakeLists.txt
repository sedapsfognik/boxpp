# =============================================================================
# ledger_service protocol — YAML specs → generated code
# =============================================================================
#   spec/service/LedgerService.yaml    the service: HTTP, RabbitMQ, chron
#   spec/models/…                      request/response models, payment events
#   spec/types/…, spec/enums/…         PlayerId, EntryId, Money, IdempotencyKey; Currency
# C++ namespace ledger_api (the engine's own namespace is `ledger`).
# =============================================================================
boxpp_generate_protocol(
    NAMESPACE     ledger_api
    PROTOCOL      ledger
    SPEC_DIR      ${CMAKE_CURRENT_SOURCE_DIR}/spec
    GENERATED_DIR ${CMAKE_CURRENT_SOURCE_DIR}/generated
)
