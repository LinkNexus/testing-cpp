// A complete test program. One file defines TESTING_MAIN (or link
// testing::main instead and leave it out).
#define TESTING_MAIN
#include <testing/testing.hpp>

#include <stdexcept>
#include <vector>

static double average(const std::vector<double> &values) {
  if (values.empty())
    throw std::invalid_argument("average of nothing");
  double sum = 0;
  for (double v : values)
    sum += v;
  return sum / static_cast<double>(values.size());
}

TEST(average_of_values) {
  const std::vector<double> values{1, 2, 3, 4};
  REQUIRE_EQ(values.size(), 4u); // stop here if setup is wrong
  CHECK_NEAR(average(values), 2.5, 1e-12);
}

TEST(average_rejects_empty) {
  CHECK_THROWS_AS(average({}), std::invalid_argument);
}

TEST(average_in_a_loop) {
  for (int n = 1; n <= 5; ++n) {
    INFO("n = ", n); // printed as a note if a check below fails
    std::vector<double> values(static_cast<std::size_t>(n), 7.0);
    CHECK_EQ(average(values), 7.0);
  }
}
