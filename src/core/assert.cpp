#include "core/assert.h"
#include "core/format.h"
#include "core/logger.h"

#ifndef NE_BUILD_SHIPPING

namespace ne {

void assertFailed(const char* iCondition, const char* iFile, int iLine) {
  assertFailed(iCondition, iFile, iLine, "%s", ""); // An empty format string would trip GCC's -Wformat-zero-length
}

void assertFailed(const char* iCondition, const char* iFile, int iLine, const char* iFormat, ...) {
  va_list args;
  va_start(args, iFormat);
  const std::string message = vformat(iFormat, args);
  va_end(args);
  NE_FATAL("ASSERTION FAILED: %s\n  Condition: %s\n  File: %s\n  Line: %d", message.c_str(), iCondition, iFile, iLine);
}

} // namespace ne

#endif
