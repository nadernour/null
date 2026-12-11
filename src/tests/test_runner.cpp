#include "tests/test_runner.h"
#include "core/format.h"
#include <map>

#ifndef NE_BUILD_SHIPPING

namespace ne::test {

TestRegistry& TestRegistry::get() {
  static TestRegistry instance;
  return instance;
}

void TestRegistry::registerTest(const TestCase& iTestCase) { mTests.push_back(iTestCase); }

const std::vector<TestCase>& TestRegistry::getTests() const { return mTests; }

int TestRegistry::runAll(Application& ioApp) {
  NE_LOG("==================================================");
  NE_LOG("          STARTING NULL ENGINE TEST SUITE         ");
  NE_LOG("==================================================");

  TestContext totalCtx;
  std::map<std::string, std::vector<const TestCase*>> suiteMap;
  for (const auto& testCase : mTests) {
    suiteMap[testCase.suiteName].push_back(&testCase);
  }

  for (const auto& [suiteName, tests] : suiteMap) {
    NE_LOG("[RUNNING SUITE] %s", suiteName.c_str());
    TestContext suiteCtx{.app = &ioApp};
    for (const auto* testCase : tests) {
      NE_VERBOSE("  [RUNNING TEST] %s", testCase->testName);
      testCase->func(suiteCtx);
    }
    totalCtx.passes += suiteCtx.passes;
    totalCtx.failures += suiteCtx.failures;

    if (suiteCtx.isSuccess()) {
      NE_LOG("[PASSED] %s (Tests: %zu, Checks Passed: %u)", suiteName.c_str(), tests.size(), suiteCtx.passes);
    } else {
      NE_WARN("[FAILED] %s (Tests: %zu, Passed: %u, Failed: %u)", suiteName.c_str(), tests.size(), suiteCtx.passes,
              suiteCtx.failures);
    }
  }

  NE_LOG("==================================================");
  if (totalCtx.isSuccess()) {
    NE_LOG("ALL UNIT TEST SUITES PASSED (Total Tests: %zu, Total Checks: %u)", mTests.size(), totalCtx.passes);
    NE_LOG("==================================================");
    return 0;
  } else {
    NE_WARN("TEST SUITE FAILED (Total Tests: %zu, Passed: %u, Failed: %u)", mTests.size(), totalCtx.passes, totalCtx.failures);
    NE_LOG("==================================================");
    return 1;
  }
}

int runAllTests(Application& ioApp) { return TestRegistry::get().runAll(ioApp); }

void testFailed(const char* iCondition, const char* iFile, int iLine) {
  testFailed(iCondition, iFile, iLine, "%s", ""); // An empty format string would trip GCC's -Wformat-zero-length
}

void testFailed(const char* iCondition, const char* iFile, int iLine, const char* iFormat, ...) {
  va_list args;
  va_start(args, iFormat);
  const std::string message = vformat(iFormat, args);
  va_end(args);
  NE_ERROR("[TEST FAIL] %s\n  Condition: %s\n  File: %s\n  Line: %d", message.c_str(), iCondition, iFile, iLine);
}

} // namespace ne::test

#endif
