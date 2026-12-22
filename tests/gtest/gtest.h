#pragma once
// Kindle: the handful of GoogleTest macros the dyad.ink host tests copied
// into tests/dyadink/ use, so they run unchanged with plain g++ (no gtest
// dependency). Build with -Itests -DMINI_GTEST_MAIN for main().

#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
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
// One failed check: prints on destruction, after any `<< message`.
struct Msg {
  const char* file;
  int line;
  const char* expr;
  std::ostringstream text;
  Msg(const char* f, int l, const char* e) : file(f), line(l), expr(e) {}
  template <class T>
  Msg& operator<<(const T& v) {
    text << v;
    return *this;
  }
  ~Msg() {
    const std::string extra = text.str();
    std::printf("FAIL %s:%d: %s%s%s\n", file, line, expr, extra.empty() ? "" : ": ", extra.c_str());
    ++failures();
  }
};
// Lets an ASSERT return from a void test after its message.
struct Void {
  void operator=(const Msg&) {}
};
}  // namespace mini_gtest

// As in GoogleTest: `switch` keeps a following `else` from binding here.
#define MG_EXPECT(c, e) \
  switch (0)            \
  case 0:               \
  default:              \
    if (c)              \
      ;                 \
    else                \
      mini_gtest::Msg(__FILE__, __LINE__, e)
#define MG_ASSERT(c, e) \
  switch (0)            \
  case 0:               \
  default:              \
    if (c)              \
      ;                 \
    else                \
      return mini_gtest::Void() = mini_gtest::Msg(__FILE__, __LINE__, e)

#define TEST(suite, name)                                                                   \
  static void suite##_##name();                                                             \
  static mini_gtest::Register suite##_##name##_reg(#suite, #name, &suite##_##name);         \
  static void suite##_##name()

#define EXPECT_TRUE(c) MG_EXPECT((c), #c)
#define EXPECT_FALSE(c) MG_EXPECT(!(c), "!(" #c ")")
#define EXPECT_EQ(a, b) MG_EXPECT((a) == (b), #a " == " #b)
#define EXPECT_NE(a, b) MG_EXPECT((a) != (b), #a " != " #b)
#define EXPECT_LT(a, b) MG_EXPECT((a) < (b), #a " < " #b)
#define EXPECT_GT(a, b) MG_EXPECT((a) > (b), #a " > " #b)
#define EXPECT_GE(a, b) MG_EXPECT((a) >= (b), #a " >= " #b)
#define EXPECT_LE(a, b) MG_EXPECT((a) <= (b), #a " <= " #b)
#define EXPECT_STREQ(a, b) MG_EXPECT(std::string(a) == std::string(b), #a " == " #b)
#define EXPECT_NEAR(a, b, tol) MG_EXPECT(std::fabs(static_cast<double>(a) - static_cast<double>(b)) <= (tol), \
                                         "|" #a " - " #b "| <= " #tol)
#define ASSERT_TRUE(c) MG_ASSERT((c), #c)
#define ASSERT_FALSE(c) MG_ASSERT(!(c), "!(" #c ")")
#define ASSERT_EQ(a, b) MG_ASSERT((a) == (b), #a " == " #b)
#define ASSERT_NE(a, b) MG_ASSERT((a) != (b), #a " != " #b)
#define ASSERT_GE(a, b) MG_ASSERT((a) >= (b), #a " >= " #b)
#define ASSERT_GT(a, b) MG_ASSERT((a) > (b), #a " > " #b)
#define ASSERT_LE(a, b) MG_ASSERT((a) <= (b), #a " <= " #b)
#define ASSERT_LT(a, b) MG_ASSERT((a) < (b), #a " < " #b)

#ifdef MINI_GTEST_MAIN
int main() {
  for (const auto& c : mini_gtest::cases()) c.fn();
  std::printf("%zu tests, %d failures\n", mini_gtest::cases().size(), mini_gtest::failures());
  return mini_gtest::failures() ? 1 : 0;
}
#endif
