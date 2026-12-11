#include "core/format.h"
#include <cstdio>

namespace ne {

std::string format(const char* iFormat, ...) {
  va_list args;
  va_start(args, iFormat);
  std::string result = vformat(iFormat, args);
  va_end(args);
  return result;
}

std::string vformat(const char* iFormat, va_list iArgs) {
  va_list retryArgs;
  va_copy(retryArgs, iArgs); // vsnprintf consumes iArgs
  char buffer[512];          // Most messages fit, so vsnprintf usually runs once
  const int length = std::vsnprintf(buffer, sizeof(buffer), iFormat, iArgs);
  std::string result;
  if (length > 0 && static_cast<size_t>(length) < sizeof(buffer)) {
    result.assign(buffer, static_cast<size_t>(length));
  } else if (length > 0) {
    result.resize(static_cast<size_t>(length));
    std::vsnprintf(result.data(), result.size() + 1, iFormat, retryArgs);
  }
  va_end(retryArgs);
  return result;
}

} // namespace ne
