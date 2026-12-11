#include "tests/temp_directory.h"
#include "core/logger.h"
#include <format>
#include <random>

#ifndef NE_BUILD_SHIPPING

namespace ne::test {

TempDirectory::TempDirectory() {
  std::random_device random;
  // create_directory is false when another directory already has the name, so the loop draws another
  do {
    mPath = std::filesystem::temp_directory_path() / std::format("null_test_{:08x}", random());
  } while (!std::filesystem::create_directory(mPath));
}

TempDirectory::~TempDirectory() {
  std::error_code error;
  std::filesystem::remove_all(mPath, error);
  if (error) {
    NE_WARN("TempDirectory: Couldn't delete {}: {}", mPath.string(), error.message());
  }
}

} // namespace ne::test

#endif
