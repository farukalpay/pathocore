#pragma once

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace pathocore::test {

using TestFn = void (*)();

struct TestCase {
  std::string name;
  TestFn fn = nullptr;
};

inline std::vector<TestCase> &registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Register {
  Register(std::string name, TestFn fn) {
    registry().push_back({std::move(name), fn});
  }
};

inline void require(const bool condition, const char *message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

inline int runAll() {
  int failures = 0;
  for (const TestCase &test : registry()) {
    try {
      test.fn();
      std::cout << "[ok] " << test.name << '\n';
    } catch (const std::exception &error) {
      ++failures;
      std::cerr << "[fail] " << test.name << ": " << error.what() << '\n';
    }
  }
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

} // namespace pathocore::test

#define PATHOCORE_TEST(NAME)                                                                      \
  void NAME();                                                                                    \
  static ::pathocore::test::Register NAME##_registration(#NAME, &NAME);                           \
  void NAME()

#define PATHOCORE_REQUIRE(COND) ::pathocore::test::require((COND), #COND)
