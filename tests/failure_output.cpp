// Tests that are *meant* to fail; tests/check_output.cmake runs this binary
// and asserts on its output and exit status.
#include <testing/testing.hpp>

#include <cstdint>
#include <stdexcept>
#include <vector>

TEST(fails_eq) {
  const std::uint8_t health = 3;
  CHECK_EQ(health, 4);
  CHECK_EQ(std::vector<int>({1, 2}), std::vector<int>({1, 3}));
}

TEST(fails_near) { CHECK_NEAR(-1.0f, 1.0f, 0.001); }

TEST(fails_require_then_stops) {
  REQUIRE(1 == 2);
  CHECK(false); // never reached
}

TEST(fails_with_context) {
  int i = 7;
  INFO("while checking i");
  CAPTURE(i);
  CHECK_LT(i, 5);
}

TEST(fails_unexpected_exception) {
  CHECK(true);
  throw std::runtime_error("boom");
}

TEST(fails_throws_as) {
  CHECK_THROWS_AS(throw std::runtime_error("x"), std::logic_error);
  CHECK_THROWS(0);
}

TEST(passes) { CHECK(true); }

TEST(crash_segv) {
  volatile int *p = nullptr;
  *p = 1;
}

TEST(crash_abort) { std::abort(); }
