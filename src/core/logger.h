#pragma once

#include "core/defines.h"
#include <cstdint>

namespace ne {

class Logger {
public:
  enum class LogLevel : uint8_t { Verbose, Log, Warn, Error, Fatal };

  static void init(bool iVerbose);
  static void log(LogLevel iLevel, const char* iFormat, ...) NE_PRINTF_FORMAT(2, 3); // printf-style
};

} // namespace ne

#define NE_VERBOSE(...) ne::Logger::log(ne::Logger::LogLevel::Verbose, __VA_ARGS__)
#define NE_LOG(...) ne::Logger::log(ne::Logger::LogLevel::Log, __VA_ARGS__)
#define NE_WARN(...) ne::Logger::log(ne::Logger::LogLevel::Warn, __VA_ARGS__)
#define NE_ERROR(...) ne::Logger::log(ne::Logger::LogLevel::Error, __VA_ARGS__)
#define NE_FATAL(...) ne::Logger::log(ne::Logger::LogLevel::Fatal, __VA_ARGS__)
