#pragma once
// Kindle: the handful of GoogleTest macros the dyad.ink host tests copied
// into tests/dyadink/ use, so they run unchanged with plain g++ (no gtest
// dependency). Build with -Itests -DMINI_GTEST_MAIN for main().

#include <cstdio>
#include <vector>

namespace mini_gtest {
struct Case {
  const char* suite;
  const char* name;
  void (*fn)();
};
inline std::vector<Case>& cases() {
  static std::vector<Case> all;
  return all;
}
inline int& failures() {
  static int n = 0;
  return n;
}
struct Register {
  Register(const char* suite, const char* name, void (*fn)()) { cases().push_back({suite, name, fn}); }
};
inline bool fail(const char* file, int line, const char* expr) {
  std::printf("FAIL %s:%d: %s\n", file, line, expr);
  ++failures();
  return false;
}
}  // namespace mini_gtest

#define TEST(suite, name)                                                                   \
  static void suite##_##name();                                                             \
  static mini_gtest::Register suite##_##name##_reg(#suite, #name, &suite##_##name);         \
  static void suite##_##name()

#define EXPECT_TRUE(c) ((c) ? true : mini_gtest::fail(__FILE__, __LINE__, #c))
#define EXPECT_FALSE(c) (!(c) ? true : mini_gtest::fail(__FILE__, __LINE__, "!(" #c ")"))
#define EXPECT_EQ(a, b) (((a) == (b)) ? true : mini_gtest::fail(__FILE__, __LINE__, #a " == " #b))
#define EXPECT_NE(a, b) (((a) != (b)) ? true : mini_gtest::fail(__FILE__, __LINE__, #a " != " #b))
#define EXPECT_LT(a, b) (((a) < (b)) ? true : mini_gtest::fail(__FILE__, __LINE__, #a " < " #b))
#define EXPECT_GE(a, b) (((a) >= (b)) ? true : mini_gtest::fail(__FILE__, __LINE__, #a " >= " #b))
#define ASSERT_FALSE(c) \
  do {                  \
    if (!EXPECT_FALSE(c)) return; \
  } while (0)
#define ASSERT_TRUE(c) \
  do {                 \
    if (!EXPECT_TRUE(c)) return; \
  } while (0)
#define ASSERT_EQ(a, b) \
  do {                  \
    if (!EXPECT_EQ(a, b)) return; \
  } while (0)

#ifdef MINI_GTEST_MAIN
int main() {
  for (const auto& c : mini_gtest::cases()) c.fn();
  std::printf("%zu tests, %d failures\n", mini_gtest::cases().size(), mini_gtest::failures());
  return mini_gtest::failures() ? 1 : 0;
}
#endif
