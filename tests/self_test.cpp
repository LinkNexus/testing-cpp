// Tests that must pass. Exercises value printing, comparison semantics and
// pattern matching through the public macros.
#include <testing/testing.hpp>

#include <array>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

enum class Phase : unsigned char { lobby = 1, playing = 2 };
enum class Named { a };
std::ostream &operator<<(std::ostream &out, Named) { return out << "Named::a"; }

struct Opaque {
  int x;
};

struct Vec2 {
  float x, y;
  bool operator==(const Vec2 &) const = default;
};
std::ostream &operator<<(std::ostream &out, const Vec2 &v) {
  return out << "(" << v.x << ", " << v.y << ")";
}

#if defined(__cpp_lib_format)
// Printable only through std::formatter, not operator<<.
struct Formatted {
  int id;
};
#endif

int throwing(int x) {
  if (x < 0)
    throw std::invalid_argument("negative");
  return x;
}

// Helper functions can REQUIRE too: the FatalCheck propagates to the runner.
void require_positive(int x) { REQUIRE(x > 0); }

} // namespace

#if defined(__cpp_lib_format)
template <> struct std::formatter<Formatted> : std::formatter<int> {
  auto format(const Formatted &f, std::format_context &ctx) const {
    return std::format_to(ctx.out(), "Formatted#{}", f.id);
  }
};
#endif

using testing::show;

TEST(show_scalars) {
  CHECK_EQ(show(true), "true");
  CHECK_EQ(show(std::uint8_t{7}), "7");
  CHECK_EQ(show(std::int8_t{-3}), "-3");
  CHECK_EQ(show('a'), "'a'");
  CHECK_EQ(show('\n'), "'\\n'");
  CHECK_EQ(show(42), "42");
  CHECK_EQ(show(-1ll), "-1");
  CHECK_EQ(show(0.1), "0.1");
  CHECK_EQ(show(0.1f), "0.1");
  CHECK_EQ(show(1.0), "1");
  CHECK_EQ(show(0.1 + 0.2), "0.30000000000000004");
  CHECK_EQ(show(nullptr), "nullptr");
}

TEST(show_strings) {
  CHECK_EQ(show("hi"), "\"hi\"");
  CHECK_EQ(show(std::string("a\"b\n")), "\"a\\\"b\\n\"");
  CHECK_EQ(show(std::string_view("x")), "\"x\"");
  const char *null_string = nullptr;
  CHECK_EQ(show(null_string), "nullptr");
}

TEST(show_enums) {
  CHECK_EQ(show(Phase::playing), "2");
  CHECK_EQ(show(Named::a), "Named::a");
}

TEST(show_compound) {
  CHECK_EQ(show(std::vector<int>{1, 2, 3}), "[1, 2, 3]");
  CHECK_EQ(show(std::array<std::uint8_t, 2>{1, 2}), "[1, 2]");
  CHECK_EQ(show(std::map<std::string, int>{{"a", 1}}), "[(\"a\", 1)]");
  CHECK_EQ(show(std::optional<int>{}), "nullopt");
  CHECK_EQ(show(std::optional<int>{5}), "5");
  CHECK_EQ(show(std::tuple<int, char>{1, 'x'}), "(1, 'x')");
  CHECK_EQ(show(std::pair<int, bool>{1, true}), "(1, true)");
  CHECK_EQ(show(Vec2{1.5f, 2}), "(1.5, 2)");
  CHECK_EQ(show(Opaque{1}), "<unprintable>");
#if defined(__cpp_lib_format)
  CHECK_EQ(show(Formatted{3}), "Formatted#3");
#endif
  int target = 0;
  CHECK(show(&target).starts_with("0x") || show(&target).size() > 1);
  CHECK_NE(show(&target), "1"); // not printed as a bool
  int *null_int = nullptr;
  CHECK_EQ(show(null_int), "nullptr");
  std::vector<int> many(40, 0);
  CHECK(show(many).ends_with(", ...]"));
}

TEST(comparisons) {
  CHECK_EQ(1, 1);
  CHECK_NE(1, 2);
  CHECK_LT(1, 2);
  CHECK_LE(2, 2);
  CHECK_GT(3, 2);
  CHECK_GE(3, 3);
  // Mixed signedness compares by value, without -Wsign-compare noise.
  CHECK_LT(-1, 0u);
  CHECK_NE(-1, static_cast<unsigned>(-1));
  CHECK_EQ(std::size_t{3}, 3);
  // C strings compare by content.
  const char buffer[] = "abc";
  CHECK_EQ(static_cast<const char *>(buffer), "abc");
  CHECK_LT("abc", "abd");
  CHECK_EQ(std::string("x"), "x");
  CHECK_EQ((Vec2{1, 2}), (Vec2{1, 2})); // braces with commas need parens
  CHECK_EQ(Phase::lobby, Phase::lobby);
}

TEST(boolean_checks) {
  CHECK(true);
  CHECK_FALSE(false);
  REQUIRE(1 + 1 == 2);
  REQUIRE_FALSE(1 + 1 == 3);
  // Commas inside template arguments need no extra parentheses.
  CHECK(std::is_same_v<std::pair<int, int>, std::pair<int, int>>);
  // Checks are expressions.
  if (!CHECK(true))
    FAIL("unreachable");
}

TEST(near) {
  CHECK_NEAR(0.1 + 0.2, 0.3, 1e-12);
  CHECK_NEAR(1.0f, 1.0000001f, 1e-6);
  CHECK_NEAR(1.0 / 0.0, 1.0 / 0.0, 0.0);
  REQUIRE_NEAR(10, 11, 1);
}

TEST(exceptions) {
  CHECK_THROWS(throwing(-1));
  CHECK_THROWS_AS(throwing(-1), std::invalid_argument);
  CHECK_THROWS_AS(throwing(-1), std::logic_error); // base class matches
  CHECK_NOTHROW(throwing(1));
  REQUIRE_THROWS(throw 1);
}

TEST(helpers_can_require) { require_positive(3); }

TEST(info_scope) {
  for (int i = 0; i < 3; ++i) {
    INFO("iteration ", i);
    CAPTURE(i * 2);
    CHECK_GE(i, 0);
  }
}

TEST(skipped_test) { SKIP("not on this platform"); }

TEST(pattern_matching) {
  using testing::detail::matches;
  CHECK(matches("rail_", "test_rail_world"));
  CHECK_FALSE(matches("rail_", "road"));
  CHECK(matches("rail_*", "rail_x"));
  CHECK_FALSE(matches("rail_*", "x_rail_x"));
  CHECK(matches("*_world", "rail_world"));
  CHECK(matches("r?il", "rail"));
  CHECK(matches("*", ""));
}
