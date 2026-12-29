#pragma once

// Minimal dependency-free test harness for the C++ core.
// Tests are registered at static initialization time and executed by test_main.cpp.

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace ls_test {

struct TestFailure {
  std::string message;
};

struct TestCase {
  const char* name;
  void (*fn)();
};

inline std::vector<TestCase>& registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Registrar {
  Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

inline void fail(const std::string& message, const char* file, int line) {
  std::ostringstream os;
  os << file << ":" << line << ": " << message;
  throw TestFailure{os.str()};
}

template <typename A, typename B>
inline void check_eq(const A& a, const B& b, const char* expr_a, const char* expr_b, const char* file,
                     int line) {
  if (!(a == b)) {
    std::ostringstream os;
    os << "expected " << expr_a << " == " << expr_b << " (actual: " << a << " vs " << b << ")";
    fail(os.str(), file, line);
  }
}

inline void check_near(double a, double b, double tol, const char* expr_a, const char* expr_b,
                       const char* file, int line) {
  if (!(std::fabs(a - b) <= tol)) {
    std::ostringstream os;
    os << "expected |" << expr_a << " - " << expr_b << "| <= " << tol << " (actual: " << a
       << " vs " << b << ", diff=" << std::fabs(a - b) << ")";
    fail(os.str(), file, line);
  }
}

template <typename A, typename B>
inline void check_rel_near(double a, double b, double rel_tol, const char* expr_a,
                           const char* expr_b, const char* file, int line) {
  const double scale = std::fmax(std::fabs(a), std::fabs(b));
  const double tol = rel_tol * (scale > 1.0 ? scale : 1.0);
  if (!(std::fabs(a - b) <= tol)) {
    std::ostringstream os;
    os << "expected " << expr_a << " ~= " << expr_b << " (rel tol " << rel_tol << ", actual: " << a
       << " vs " << b << ")";
    fail(os.str(), file, line);
  }
}

}  // namespace ls_test

#define LS_TEST_CONCAT_INNER(a, b) a##b
#define LS_TEST_CONCAT(a, b) LS_TEST_CONCAT_INNER(a, b)

#define TEST_CASE(name)                                                           \
  static void name();                                                             \
  static ::ls_test::Registrar LS_TEST_CONCAT(ls_test_reg_##name, __LINE__)(#name, \
                                                                          name);  \
  static void name()

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) ::ls_test::fail("CHECK failed: " #cond, __FILE__, __LINE__); \
  } while (false)

#define CHECK_EQ(a, b) ::ls_test::check_eq((a), (b), #a, #b, __FILE__, __LINE__)

#define CHECK_NEAR(a, b, tol) \
  ::ls_test::check_near((a), (b), (tol), #a, #b, __FILE__, __LINE__)

#define CHECK_REL_NEAR(a, b, rel_tol) \
  ::ls_test::check_rel_near((a), (b), (rel_tol), #a, #b, __FILE__, __LINE__)

#define CHECK_GT(a, b)                                                          \
  do {                                                                          \
    if (!((a) > (b))) {                                                         \
      std::ostringstream os_;                                                   \
      os_ << "expected " #a " > " #b " (actual: " << (a) << " vs " << (b) << ")"; \
      ::ls_test::fail(os_.str(), __FILE__, __LINE__);                           \
    }                                                                           \
  } while (false)

#define CHECK_GE(a, b)                                                          \
  do {                                                                          \
    if (!((a) >= (b))) {                                                        \
      std::ostringstream os_;                                                   \
      os_ << "expected " #a " >= " #b " (actual: " << (a) << " vs " << (b) << ")"; \
      ::ls_test::fail(os_.str(), __FILE__, __LINE__);                           \
    }                                                                           \
  } while (false)

#define CHECK_LT(a, b)                                                          \
  do {                                                                          \
    if (!((a) < (b))) {                                                         \
      std::ostringstream os_;                                                   \
      os_ << "expected " #a " < " #b " (actual: " << (a) << " vs " << (b) << ")"; \
      ::ls_test::fail(os_.str(), __FILE__, __LINE__);                           \
    }                                                                           \
  } while (false)

#define CHECK_LE(a, b)                                                          \
  do {                                                                          \
    if (!((a) <= (b))) {                                                        \
      std::ostringstream os_;                                                   \
      os_ << "expected " #a " <= " #b " (actual: " << (a) << " vs " << (b) << ")"; \
      ::ls_test::fail(os_.str(), __FILE__, __LINE__);                           \
    }                                                                           \
  } while (false)
