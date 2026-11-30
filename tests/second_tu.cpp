// A second translation unit: checks that registration works across TUs and
// that test names may repeat functions declared elsewhere.
#include <testing/testing.hpp>

static int update() { return 1; }

TEST(update) { CHECK_EQ(update(), 1); }
