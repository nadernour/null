#pragma once

#include "core/defines.h"
#include <cstdarg>
#include <string>

namespace ne {

// printf-style. Call it as ne::format: unqualified, argument-dependent lookup can pick std::format
std::string format(const char* iFormat, ...) NE_PRINTF_FORMAT(1, 2);
std::string vformat(const char* iFormat, va_list iArgs);

} // namespace ne
