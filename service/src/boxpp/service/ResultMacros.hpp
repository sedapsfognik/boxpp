#pragma once

// The result macros: one line per call that may fail, its status written where it is decided
// (docs/proposals/ERROR_MACROS.md).
//
//   const auto allPlayerRows   = TRY(getStorage().getAllPlayerRows(player));
//   const auto latestRowLocked = OR_404(tx.getLatestRowLocked(uuid), "transaction not found by uuid: " + uuid.value());
//   const auto answer          = TRY(integration->approveDepositByPrm(tx, uuid, comment));
//   TRY(tx.lockPlayerDeposits(player));
//   RETURN_400_IF(!profile.kyc(), billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing KYC personal data");
//
// - TRY: the call must get through. A storage call that failed answers 503; our own function's
//   failure (a ServiceResult, a step's refusal) passes on with the status it chose. Its value is as it
//   was given (an optional stays an optional, a call with no value gives nothing).
// - OR_<status>: TRY, and then a value must be there: an empty optional or an empty array answers that
//   status. Gives the value inside (an array as it is). The number is only ever what the line answers when
//   there is no value.
// - RETURN_<status>_IF: a refusal; when the condition holds, the line answers that status.
// - A message (and a service's error code before it) is evaluated only when the line fails.
//
// The value macros are GCC/Clang statement expressions, `({ … })`: the block's last expression is its
// value, and a `return` inside it returns from the enclosing function (or lambda), as SerenityOS's TRY
// and Boost.Outcome's BOOST_OUTCOME_TRYX. They return a boxpp::Failure, which becomes the enclosing
// function's ServiceResult<T> or std::optional<ServiceError>; inside a storage transaction's work, that
// return rolls the transaction back.

#include <utility>

#include <boxpp/service/Failure.hpp>
#include <boxpp/service/detail/ResultMacroParts.hpp>

// Pistache's <pistache/common.h> defines a TRY of its own for its socket calls, and a service's files get
// it through the runtime's precompiled headers (the HTTP route macros). Pistache uses it only in its own
// headers, which are read by then, so boxpp's replaces it from here on: the `#undef min` / `#undef max`
// after <windows.h> pattern. A Pistache header read after this one fails the build ("TRY" redefined).
#ifdef TRY
#undef TRY
#endif

/// A call that must get through: a storage call that failed answers 503, our own function's failure
/// passes on as it chose it. Its value as it was given; nothing for a call with no value.
#define TRY(expr)                                                                                                                                              \
  ({                                                                                                                                                           \
    auto boxppResult = (expr);                                                                                                                                 \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};                                                                                          \
    }                                                                                                                                                          \
    boxpp::detail::valueOfCall(std::move(boxppResult));                                                                                                        \
  })

/// TRY, and then a value must be there: an empty optional or array answers `status` with the message. Gives the value inside.
#define BOXPP_OR_STATUS_(status, expr, ...)                                                                                                                    \
  ({                                                                                                                                                           \
    auto boxppResult = (expr);                                                                                                                                 \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};                                                                                          \
    }                                                                                                                                                          \
    if (!boxpp::detail::hasValue(boxppResult))                                                                                                                 \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::noValue(status, __VA_ARGS__)};                                                                                      \
    }                                                                                                                                                          \
    boxpp::detail::valueInside(std::move(boxppResult));                                                                                                        \
  })

#define OR_400(expr, ...) BOXPP_OR_STATUS_(400, expr, __VA_ARGS__)
#define OR_404(expr, ...) BOXPP_OR_STATUS_(404, expr, __VA_ARGS__)
#define OR_409(expr, ...) BOXPP_OR_STATUS_(409, expr, __VA_ARGS__)
#define OR_500(expr, ...) BOXPP_OR_STATUS_(500, expr, __VA_ARGS__)
#define OR_502(expr, ...) BOXPP_OR_STATUS_(502, expr, __VA_ARGS__)

/// A refusal: when `cond` holds, the line answers `status` with the message (a service's error code before it).
#define BOXPP_RETURN_IF_(status, cond, ...)                                                                                                                    \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    if (cond)                                                                                                                                                  \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::noValue(status, __VA_ARGS__)};                                                                                      \
    }                                                                                                                                                          \
  } while (false)

#define RETURN_400_IF(cond, ...) BOXPP_RETURN_IF_(400, cond, __VA_ARGS__)
#define RETURN_404_IF(cond, ...) BOXPP_RETURN_IF_(404, cond, __VA_ARGS__)
#define RETURN_409_IF(cond, ...) BOXPP_RETURN_IF_(409, cond, __VA_ARGS__)
#define RETURN_500_IF(cond, ...) BOXPP_RETURN_IF_(500, cond, __VA_ARGS__)
#define RETURN_502_IF(cond, ...) BOXPP_RETURN_IF_(502, cond, __VA_ARGS__)
#define RETURN_503_IF(cond, ...) BOXPP_RETURN_IF_(503, cond, __VA_ARGS__)
