#pragma once

#include "core/defines.h"
#include <cstdlib>

#ifndef NE_BUILD_SHIPPING
namespace ne {
// Logs the failure as one line; NE_ASSERT then breaks and aborts, so the debugger stops at the assert
void assertFailed(const char* iCondition, const char* iFile, int iLine);
void assertFailed(const char* iCondition, const char* iFile, int iLine, const char* iFormat, ...) NE_PRINTF_FORMAT(4, 5);
} // namespace ne

#define NE_ASSERT(condition, ...)                                                                                                \
  do {                                                                                                                           \
    if (!(condition)) {                                                                                                          \
      ne::assertFailed(#condition, __FILE__, __LINE__ __VA_OPT__(, ) __VA_ARGS__);                                               \
      NE_BREAK();                                                                                                                \
      std::abort();                                                                                                              \
    }                                                                                                                            \
  } while (false)

#else
#define NE_ASSERT(condition, ...)                                                                                                \
  do {                                                                                                                           \
    (void)sizeof(condition); /* Marks the operands used without evaluating them */                                               \
  } while (false)
#endif
