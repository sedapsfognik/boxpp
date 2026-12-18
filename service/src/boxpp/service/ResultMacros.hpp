#pragma once

// The result macros: one line per call that may fail, its status written where it is decided
// (docs/proposals/ERROR_MACROS.md).
//
//   const auto allPlayerRows   = OR_503(getStorage().getAllPlayerRows(player));
//   const auto latestRowLocked = OR_404(tx.getLatestRowLocked(uuid), "transaction not found by uuid: " + uuid.value());
//   const auto answer          = OR_RETURN(integration->approveDepositByPrm(tx, uuid, comment));
//   RETURN_503_IF_FAILED(tx.lockPlayerDeposits(player));
//   RETURN_400_IF(!profile.kyc(), billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "missing KYC personal data");
//
// - A call that didn't get through always answers 503: a storage call that failed.
// - The number is what the line answers when the call got through but gave no value: an empty
//   optional. OR_503 is the one that keeps the value as it is (an optional stays optional): only the
//   call may fail.
// - OR_RETURN and RETURN_IF_FAILED pass our own function's failure on with the status it chose.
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

/// A storage call that must get through; its value as it is. OR_503(expr) or OR_503(expr, "what it reads").
#define OR_503(expr, ...)                                                                                                                                      \
  ({                                                                                                                                                           \
    auto boxppResult = (expr);                                                                                                                                 \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::unavailableFailure(boxppResult __VA_OPT__(, ) __VA_ARGS__)};                                                        \
    }                                                                                                                                                          \
    boxpp::detail::valueOfCall(std::move(boxppResult));                                                                                                        \
  })

/// A call that must get through (503 otherwise; our own function's failure as it chose) and give a value;
/// an empty optional answers `status` with the message. Gives the value inside.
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

/// Our own function's result: its failure passes on as it chose it; its value as it is.
#define OR_RETURN(expr)                                                                                                                                        \
  ({                                                                                                                                                           \
    auto boxppResult = (expr);                                                                                                                                 \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};                                                                                          \
    }                                                                                                                                                          \
    boxpp::detail::valueOfCall(std::move(boxppResult));                                                                                                        \
  })

/// Our own call with no value (a ServiceResult<void>, a step's std::optional<ServiceError> refusal):
/// its failure passes on as it chose it.
#define RETURN_IF_FAILED(expr)                                                                                                                                 \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    const auto boxppResult = (expr);                                                                                                                           \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::callFailure(boxppResult)};                                                                                          \
    }                                                                                                                                                          \
  } while (false)

/// A storage call with no value (a write, StorageResult<void>): 503 when it failed.
#define RETURN_503_IF_FAILED(expr, ...)                                                                                                                        \
  do                                                                                                                                                           \
  {                                                                                                                                                            \
    const auto boxppResult = (expr);                                                                                                                           \
    if (!boxpp::detail::gotThrough(boxppResult))                                                                                                               \
    {                                                                                                                                                          \
      return boxpp::Failure{boxpp::detail::unavailableFailure(boxppResult __VA_OPT__(, ) __VA_ARGS__)};                                                        \
    }                                                                                                                                                          \
  } while (false)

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
