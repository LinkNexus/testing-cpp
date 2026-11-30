#pragma once

/// testing-cpp: a small, zero-dependency, header-only test harness for C++20.
///
///     #include <testing/testing.hpp>
///
///     TEST(addition_works) {
///       REQUIRE(setupSucceeded());   // abandons this test on failure
///       CHECK_EQ(1 + 1, 2);          // records and keeps going
///       CHECK_NEAR(0.1 + 0.2, 0.3, 1e-9);
///     }
///
/// Exactly one translation unit provides `main`: either link the
/// `testing::main` CMake target, or `#define TESTING_MAIN` before including
/// this header in one .cpp file. To own `main` yourself, call
/// `testing::run(argc, argv)`.
///
/// Failures are printed in the compiler's own diagnostic format
/// (`file:line:col: error: message [test]`) so vim's quickfix, VS Code problem
/// matchers and Emacs compilation-mode can jump straight to them.

#include <version>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <iterator>
#include <mutex>
#include <optional>
#include <ostream>
#include <ranges>
#include <source_location>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__cpp_lib_format)
#include <format>
#endif

#if defined(_WIN32)
#include <io.h>
#define TESTING_DETAIL_WINDOWS 1
#elif defined(__EMSCRIPTEN__)
#include <unistd.h>
#define TESTING_DETAIL_EMSCRIPTEN 1
#else
#include <unistd.h>
#define TESTING_DETAIL_POSIX 1
#endif

namespace testing {

// ---------------------------------------------------------------------------
// Public types
// ---------------------------------------------------------------------------

/// Thrown by REQUIRE-style checks to abandon the current test; caught by the
/// runner so the remaining tests still run. Helper functions may throw it
/// directly after reporting a failure with `testing::fail`.
struct FatalCheck {};

/// Thrown by SKIP(...) to mark the current test as skipped.
struct SkipTest {
  std::string reason;
};

struct TestCase {
  const char *name;
  void (*fn)();
  std::source_location where;
};

/// All registered tests, in registration order. A function-local static so
/// registration from other translation units' static initializers can't race
/// the vector's own construction.
inline std::vector<TestCase> &registry() {
  static std::vector<TestCase> tests;
  return tests;
}

struct Registrar {
  Registrar(const char *name, void (*fn)(),
            std::source_location where = std::source_location::current()) {
    registry().push_back({name, fn, where});
  }
};

// ---------------------------------------------------------------------------
// Value printing
// ---------------------------------------------------------------------------

template <typename T> std::string show(const T &value);

namespace detail {

template <typename T>
concept ostreamable = requires(std::ostream &out, const T &value) {
  out << value;
};

#if defined(__cpp_lib_format)
template <typename T>
concept formattable =
    std::is_default_constructible_v<std::formatter<T, char>> &&
    requires(const T &value) { std::format("{}", value); };
#else
template <typename T>
concept formattable = false;
#endif

template <typename T>
concept tuple_like = requires { std::tuple_size<T>::value; };

template <typename T> struct is_optional : std::false_type {};
template <typename T> struct is_optional<std::optional<T>> : std::true_type {};

template <typename T>
concept char_type =
    std::is_same_v<T, char> || std::is_same_v<T, wchar_t> ||
    std::is_same_v<T, char8_t> || std::is_same_v<T, char16_t> ||
    std::is_same_v<T, char32_t>;

template <typename T>
concept c_string =
    std::is_pointer_v<std::decay_t<T>> &&
    std::is_same_v<std::remove_cv_t<std::remove_pointer_t<std::decay_t<T>>>,
                   char>;

inline std::string quote(std::string_view text, char delimiter = '"') {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(text.size() + 2);
  out += delimiter;
  for (const char ch : text) {
    switch (ch) {
    case '\n': out += "\\n"; break;
    case '\t': out += "\\t"; break;
    case '\r': out += "\\r"; break;
    case '\\': out += "\\\\"; break;
    default:
      if (ch == delimiter) {
        out += '\\';
        out += ch;
      } else if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7f) {
        out += "\\x";
        out += hex[(static_cast<unsigned char>(ch) >> 4) & 0xf];
        out += hex[static_cast<unsigned char>(ch) & 0xf];
      } else {
        out += ch;
      }
    }
  }
  out += delimiter;
  return out;
}

/// Shortest `%g` rendering that reads back as the same value, so `0.1f`
/// prints as `0.1` but two values that differ in the last bit never print
/// identically.
template <typename F> std::string show_floating(F value) {
  char buffer[64];
  for (int precision = 6; precision <= 17; ++precision) {
    std::snprintf(buffer, sizeof buffer, "%.*g", precision,
                  static_cast<double>(value));
    F parsed;
    if constexpr (std::is_same_v<F, float>)
      parsed = std::strtof(buffer, nullptr);
    else
      parsed = static_cast<F>(std::strtod(buffer, nullptr));
    if (parsed == value || value != value) // NaN never round-trips
      break;
  }
  return buffer;
}

template <typename R> std::string show_range(const R &range) {
  constexpr std::size_t limit = 32;
  std::string out = "[";
  std::size_t count = 0;
  for (const auto &element : range) {
    if (count == limit) {
      out += ", ...";
      break;
    }
    if (count++ != 0)
      out += ", ";
    out += ::testing::show(element);
  }
  out += ']';
  return out;
}

template <typename T> std::string show_tuple(const T &value) {
  std::string out = "(";
  std::apply(
      [&out](const auto &...elements) {
        std::size_t index = 0;
        ((out += (index++ == 0 ? "" : ", "), out += ::testing::show(elements)),
         ...);
      },
      value);
  out += ')';
  return out;
}

} // namespace detail

/// Renders a value for failure output. Never fails to compile: types with no
/// `operator<<`, `std::formatter`, or range/tuple/optional shape print as
/// `<unprintable>`.
///
///  - `uint8_t`/`int8_t` print as numbers, not control characters;
///  - `char` prints quoted, strings print quoted and escaped;
///  - enums use `operator<<` if one exists, otherwise their underlying value;
///  - floats print with the fewest digits that round-trip.
template <typename T> std::string show(const T &value) {
  using U = std::remove_cvref_t<T>;
  using D = std::decay_t<T>;

  if constexpr (std::is_same_v<U, bool>) {
    return value ? "true" : "false";
  } else if constexpr (std::is_same_v<U, std::nullptr_t>) {
    return "nullptr";
  } else if constexpr (detail::c_string<T>) {
    const char *text = value;
    return text ? detail::quote(text) : "nullptr";
  } else if constexpr (std::is_convertible_v<const T &, std::string_view>) {
    return detail::quote(std::string_view(value));
  } else if constexpr (std::is_same_v<U, char>) {
    return detail::quote(std::string_view(&value, 1), '\'');
  } else if constexpr (detail::char_type<U>) {
    return std::to_string(static_cast<unsigned long>(value));
  } else if constexpr (std::is_enum_v<U>) {
    if constexpr (detail::ostreamable<U>) {
      std::ostringstream out;
      out << value;
      return out.str();
    } else {
      return std::to_string(
          static_cast<long long>(static_cast<std::underlying_type_t<U>>(value)));
    }
  } else if constexpr (std::is_integral_v<U>) {
    return std::to_string(+value);
  } else if constexpr (std::is_floating_point_v<U>) {
    return detail::show_floating(value);
  } else if constexpr (std::is_pointer_v<D> &&
                       std::is_function_v<std::remove_pointer_t<D>>) {
    return value ? "<function>" : "nullptr";
  } else if constexpr (std::is_pointer_v<D>) {
    if (!value)
      return "nullptr";
    std::ostringstream out;
    // Via uintptr_t: C++20 has no operator<< for `const volatile void *`.
    out << reinterpret_cast<const void *>(
        reinterpret_cast<std::uintptr_t>(value));
    return out.str();
  } else if constexpr (std::is_member_pointer_v<U>) {
    return value ? "<member pointer>" : "nullptr";
  } else if constexpr (detail::ostreamable<U>) {
    std::ostringstream out;
    out << value;
    return out.str();
    // Containers before std::format, so output doesn't change between C++20
    // and C++23 (whose std::format also handles ranges and tuples).
  } else if constexpr (detail::is_optional<U>::value) {
    return value ? ::testing::show(*value) : "nullopt";
  } else if constexpr (std::ranges::input_range<const U>) {
    return detail::show_range(value);
  } else if constexpr (detail::tuple_like<U>) {
    return detail::show_tuple(value);
  } else if constexpr (detail::formattable<U>) {
#if defined(__cpp_lib_format)
    return std::format("{}", value);
#endif
  } else {
    return "<unprintable>";
  }
}

// ---------------------------------------------------------------------------
// Runtime state and reporting
// ---------------------------------------------------------------------------

namespace detail {

struct ContextEntry {
  std::string message;
  std::source_location where;
};

struct State {
  std::atomic<int> checks{0};
  std::atomic<int> failures{0};
  std::atomic<const TestCase *> current{nullptr};
  std::mutex output;
  bool color = false;
  bool interactive = false; // stdout is a terminal
  bool line_open = false;   // a "[ RUN  ]" line is waiting for its result
  // Preformatted per test so the signal handler only has to write() them:
  // "<file:line:col>: error: crashed with " <signal> " [<test>]\n".
  std::string crash_prefix;
  std::string crash_suffix;
};

inline State &state() {
  static State instance;
  return instance;
}

inline thread_local std::vector<ContextEntry> context;
inline thread_local std::source_location last_check;
inline thread_local bool has_last_check = false;

inline void write_out(std::string_view text) {
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
}

/// Ends a pending interactive "[ RUN  ] name" line so diagnostics start on
/// their own line. Caller holds `state().output`.
inline void close_line_locked() {
  State &st = state();
  if (st.line_open) {
    write_out("\n");
    st.line_open = false;
  }
}

inline std::string location(const std::source_location &where) {
  std::string out = where.file_name();
  out += ':';
  out += std::to_string(where.line());
  if (where.column() != 0) {
    out += ':';
    out += std::to_string(where.column());
  }
  return out;
}

inline void diagnostic_locked(std::string &out, const std::source_location &where,
                              std::string_view severity,
                              std::string_view message) {
  out += location(where);
  out += ": ";
  out += severity;
  out += ": ";
  out += message;
  if (severity == "error") {
    if (const TestCase *test = state().current.load()) {
      out += " [";
      out += test->name;
      out += ']';
    }
  }
  out += '\n';
}

inline void report_failure(std::string_view message,
                           const std::source_location &where) {
  State &st = state();
  st.failures.fetch_add(1, std::memory_order_relaxed);

  std::string out;
  diagnostic_locked(out, where, "error", message);
  for (auto it = context.rbegin(); it != context.rend(); ++it)
    diagnostic_locked(out, it->where, "note", it->message);

  std::lock_guard lock(st.output);
  close_line_locked();
  write_out(out);
}

inline void begin_check(const std::source_location &where) {
  state().checks.fetch_add(1, std::memory_order_relaxed);
  last_check = where;
  has_last_check = true;
}

/// Text for INFO/FAIL/SKIP messages: strings verbatim, everything else via
/// `show`.
template <typename T> std::string text(const T &value) {
  if constexpr (c_string<T>) {
    const char *p = value;
    return p ? p : "nullptr";
  } else if constexpr (std::is_convertible_v<const T &, std::string_view>) {
    return std::string(std::string_view(value));
  } else {
    return ::testing::show(value);
  }
}

template <typename... Args> std::string concat(const Args &...args) {
  std::string out;
  ((out += text(args)), ...);
  return out;
}

class ScopedContext {
public:
  ScopedContext(std::string message,
                std::source_location where = std::source_location::current()) {
    context.push_back({std::move(message), where});
  }
  ~ScopedContext() { context.pop_back(); }
  ScopedContext(const ScopedContext &) = delete;
  ScopedContext &operator=(const ScopedContext &) = delete;
};

} // namespace detail

/// Records a failure at `where` (default: the caller). Use from helper
/// functions; follow with `throw testing::FatalCheck{}` to abandon the test.
inline void fail(std::string_view message,
                 std::source_location where = std::source_location::current()) {
  detail::report_failure(message, where);
}

inline int checkCount() { return detail::state().checks.load(); }
inline int failureCount() { return detail::state().failures.load(); }

// ---------------------------------------------------------------------------
// Check implementations (the macros below are thin wrappers)
// ---------------------------------------------------------------------------

namespace detail {

inline bool finish(bool ok, bool fatal, std::string_view message,
                   const std::source_location &where) {
  if (!ok) {
    report_failure(message, where);
    if (fatal)
      throw FatalCheck{};
  }
  return ok;
}

inline bool check(bool ok, const char *macro, const char *expr, bool fatal,
                  std::source_location where = std::source_location::current()) {
  begin_check(where);
  if (ok)
    return true;
  return finish(false, fatal, std::string(macro) + "(" + expr + ")", where);
}

enum class Op { eq, ne, lt, le, gt, ge };

/// The operator that held instead, for "1 != 2"-style messages.
constexpr std::string_view negated(Op op) {
  switch (op) {
  case Op::eq: return "!=";
  case Op::ne: return "==";
  case Op::lt: return ">=";
  case Op::le: return ">";
  case Op::gt: return "<=";
  case Op::ge: return "<";
  }
  return "?";
}

template <typename T>
concept safe_integer = std::is_integral_v<std::remove_cvref_t<T>> &&
                       !std::is_same_v<std::remove_cvref_t<T>, bool> &&
                       !char_type<std::remove_cvref_t<T>>;

template <Op op, typename A, typename B>
constexpr bool compare(const A &a, const B &b) {
  if constexpr (c_string<A> && c_string<B>) {
    // Two C strings compare by content, not by address. A null pointer only
    // equals another null pointer.
    const char *pa = a;
    const char *pb = b;
    if (!pa || !pb)
      return compare<op>(pa != nullptr, pb != nullptr);
    return compare<op>(std::string_view(pa), std::string_view(pb));
  } else if constexpr (safe_integer<A> && safe_integer<B>) {
    // Mixed signedness compares mathematically: -1 < 0u is true.
    if constexpr (op == Op::eq) return std::cmp_equal(a, b);
    if constexpr (op == Op::ne) return std::cmp_not_equal(a, b);
    if constexpr (op == Op::lt) return std::cmp_less(a, b);
    if constexpr (op == Op::le) return std::cmp_less_equal(a, b);
    if constexpr (op == Op::gt) return std::cmp_greater(a, b);
    if constexpr (op == Op::ge) return std::cmp_greater_equal(a, b);
  } else {
    if constexpr (op == Op::eq) return static_cast<bool>(a == b);
    if constexpr (op == Op::ne) return static_cast<bool>(a != b);
    if constexpr (op == Op::lt) return static_cast<bool>(a < b);
    if constexpr (op == Op::le) return static_cast<bool>(a <= b);
    if constexpr (op == Op::gt) return static_cast<bool>(a > b);
    if constexpr (op == Op::ge) return static_cast<bool>(a >= b);
  }
}

template <Op op, typename A, typename B>
bool check_compare(const A &a, const B &b, const char *macro, const char *expr_a,
                   const char *expr_b, bool fatal,
                   std::source_location where = std::source_location::current()) {
  begin_check(where);
  if (compare<op>(a, b))
    return true;
  std::string message = std::string(macro) + "(" + expr_a + ", " + expr_b +
                        ") -> " + ::testing::show(a) + " " +
                        std::string(negated(op)) + " " + ::testing::show(b);
  return finish(false, fatal, message, where);
}

inline bool check_near(double actual, double expected, double tolerance,
                       const char *macro, const char *exprs, bool fatal,
                       std::source_location where =
                           std::source_location::current()) {
  begin_check(where);
  const double diff =
      actual > expected ? actual - expected : expected - actual;
  // `actual == expected` lets matching infinities pass; NaN always fails.
  if (actual == expected || diff <= tolerance)
    return true;
  std::string message = std::string(macro) + "(" + exprs + ") -> " +
                        ::testing::show(actual) + " vs " +
                        ::testing::show(expected) + " (diff " +
                        ::testing::show(diff) + " > " +
                        ::testing::show(tolerance) + ")";
  return finish(false, fatal, message, where);
}

template <typename F>
bool check_throws(F &&body, const char *macro, const char *expr, bool fatal,
                  std::source_location where = std::source_location::current()) {
  begin_check(where);
  try {
    body();
  } catch (const FatalCheck &) {
    throw; // a REQUIRE inside the expression already failed
  } catch (const SkipTest &) {
    throw;
  } catch (...) {
    return true;
  }
  return finish(false, fatal,
                std::string(macro) + "(" + expr + ") did not throw", where);
}

template <typename E, typename F>
bool check_throws_as(F &&body, const char *macro, const char *exprs,
                     bool fatal,
                     std::source_location where =
                         std::source_location::current()) {
  begin_check(where);
  std::string got;
  try {
    body();
    got = "did not throw";
  } catch (const E &) {
    return true;
  } catch (const FatalCheck &) {
    throw;
  } catch (const SkipTest &) {
    throw;
  } catch (const std::exception &e) {
    got = std::string("threw a different exception: ") + e.what();
  } catch (...) {
    got = "threw a different exception";
  }
  return finish(false, fatal, std::string(macro) + "(" + exprs + ") " + got,
                where);
}

template <typename F>
bool check_nothrow(F &&body, const char *macro, const char *expr, bool fatal,
                   std::source_location where =
                       std::source_location::current()) {
  begin_check(where);
  std::string got;
  try {
    body();
    return true;
  } catch (const FatalCheck &) {
    throw;
  } catch (const SkipTest &) {
    throw;
  } catch (const std::exception &e) {
    got = std::string("threw: ") + e.what();
  } catch (...) {
    got = "threw a non-standard exception";
  }
  return finish(false, fatal, std::string(macro) + "(" + expr + ") " + got,
                where);
}

[[noreturn]] inline void fail_now(std::string message,
                                  std::source_location where) {
  report_failure(message, where);
  throw FatalCheck{};
}

inline void fail_check(std::string message, std::source_location where) {
  report_failure(message, where);
}

} // namespace detail

// ---------------------------------------------------------------------------
// Runner
// ---------------------------------------------------------------------------

namespace detail {

struct Options {
  std::vector<std::string> include;
  std::vector<std::string> exclude;
  bool list = false;
  bool quiet = false;
  bool fail_fast = false;
  bool crash_handler = true;
  int color = -1; // -1 auto, 0 off, 1 on
};

/// `*` matches any run, `?` any single character. A pattern without
/// wildcards matches as a substring, so `rail_` selects every rail test.
inline bool glob(std::string_view pattern, std::string_view text) {
  std::size_t p = 0, t = 0, star = std::string_view::npos, mark = 0;
  while (t < text.size()) {
    if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
      ++p;
      ++t;
    } else if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      mark = t;
    } else if (star != std::string_view::npos) {
      p = star + 1;
      t = ++mark;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*')
    ++p;
  return p == pattern.size();
}

inline bool matches(std::string_view pattern, std::string_view name) {
  if (pattern.find_first_of("*?") == std::string_view::npos)
    return name.find(pattern) != std::string_view::npos;
  return glob(pattern, name);
}

inline bool selected(const Options &options, std::string_view name) {
  for (const auto &pattern : options.exclude)
    if (matches(pattern, name))
      return false;
  if (options.include.empty())
    return true;
  for (const auto &pattern : options.include)
    if (matches(pattern, name))
      return true;
  return false;
}

inline void usage(const char *program) {
  std::printf(
      "usage: %s [options] [pattern...]\n"
      "\n"
      "Runs every test whose name matches any pattern (all tests if none).\n"
      "A pattern is a substring, or a glob when it contains * or ?.\n"
      "\n"
      "  -l, --list              list matching tests and exit\n"
      "  -e, --exclude PATTERN   skip tests matching PATTERN (repeatable)\n"
      "  -f, --fail-fast         stop after the first failing test\n"
      "  -q, --quiet             only report failures and the summary\n"
      "      --color, --no-color force colored output on or off\n"
      "      --no-crash-handler  don't install signal handlers\n"
      "  -h, --help              show this help\n",
      program);
}

/// Returns 0 to continue, otherwise the process exit code + 1.
inline int parse(int argc, char **argv, Options &options) {
  bool positional_only = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (positional_only || arg.empty() || arg[0] != '-') {
      options.include.emplace_back(arg);
    } else if (arg == "--") {
      positional_only = true;
    } else if (arg == "-l" || arg == "--list") {
      options.list = true;
    } else if (arg == "-q" || arg == "--quiet") {
      options.quiet = true;
    } else if (arg == "-f" || arg == "--fail-fast") {
      options.fail_fast = true;
    } else if (arg == "--color") {
      options.color = 1;
    } else if (arg == "--no-color") {
      options.color = 0;
    } else if (arg == "--no-crash-handler") {
      options.crash_handler = false;
    } else if (arg == "-e" || arg == "--exclude") {
      if (i + 1 == argc) {
        std::fprintf(stderr, "%s: %s needs a pattern\n", argv[0], argv[i]);
        return 3;
      }
      options.exclude.emplace_back(argv[++i]);
    } else if (arg.starts_with("--exclude=")) {
      options.exclude.emplace_back(arg.substr(10));
    } else if (arg == "-h" || arg == "--help") {
      usage(argv[0]);
      return 1;
    } else {
      std::fprintf(stderr, "%s: unknown option '%s' (see --help)\n", argv[0],
                   argv[i]);
      return 3;
    }
  }
  return 0;
}

inline bool stdout_is_terminal() {
#if defined(TESTING_DETAIL_EMSCRIPTEN)
  // Under node, isatty(stdout) is true even when the output is piped, which
  // would fill logs with colour codes and line rewrites. Always plain.
  return false;
#elif defined(TESTING_DETAIL_WINDOWS)
  return _isatty(_fileno(stdout)) != 0;
#else
  return isatty(fileno(stdout)) != 0;
#endif
}

// --- Crash reporting -------------------------------------------------------
//
// A crash (segfault, abort, trap) kills the process before the runner can
// print anything, and when stdout is piped earlier output may be lost too.
// Output is flushed line by line, and these handlers name the test that
// crashed before handing the signal back to whoever handled it before (the
// default action, or a sanitizer), so exit codes and sanitizer reports are
// unchanged.

inline void write_raw(const char *text) {
#if defined(TESTING_DETAIL_WINDOWS)
  (void)_write(1, text, static_cast<unsigned>(std::strlen(text)));
#else
  (void)!::write(1, text, std::strlen(text));
#endif
}

inline const char *signal_name(int sig) {
  switch (sig) {
  case SIGSEGV: return "SIGSEGV (segmentation fault)";
  case SIGABRT: return "SIGABRT (abort)";
  case SIGFPE: return "SIGFPE (arithmetic error)";
  case SIGILL: return "SIGILL (illegal instruction)";
#if defined(SIGBUS)
  case SIGBUS: return "SIGBUS (bus error)";
#endif
#if defined(SIGTRAP)
  case SIGTRAP: return "SIGTRAP (trap)";
#endif
  }
  return "a fatal signal";
}

inline volatile std::sig_atomic_t crash_announced = 0;

inline void announce_crash(int sig) {
  State &st = state();
  // Once only: a sanitizer that handles the first signal usually abort()s
  // afterwards, which would otherwise be reported as a second crash.
  if (crash_announced || st.current.load() == nullptr)
    return;
  crash_announced = 1;
  write_raw("\n");
  write_raw(st.crash_prefix.c_str());
  write_raw(signal_name(sig));
  write_raw(st.crash_suffix.c_str());
}

#if defined(TESTING_DETAIL_POSIX)

inline constexpr int crash_signals[] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL,
                                        SIGBUS,  SIGTRAP};
inline struct sigaction previous_actions[std::size(crash_signals)];

inline void restore_previous(int sig) {
  for (std::size_t i = 0; i < std::size(crash_signals); ++i)
    if (crash_signals[i] == sig)
      sigaction(sig, &previous_actions[i], nullptr);
}

extern "C" inline void testing_detail_crash_handler(int sig) {
  announce_crash(sig);
  restore_previous(sig);
  // Faulting instructions re-execute on return and fault again, reaching the
  // previous handler with the original siginfo (good for sanitizers). Raised
  // signals don't re-occur, so re-raise those.
  if (sig == SIGABRT || sig == SIGTRAP)
    raise(sig);
}

inline void install_crash_handlers() {
  // Separate stack so a stack overflow can still be reported.
  static char alternate_stack[64 * 1024];
  stack_t ss{};
  ss.ss_sp = alternate_stack;
  ss.ss_size = sizeof alternate_stack;
  sigaltstack(&ss, nullptr);

  struct sigaction action {};
  action.sa_handler = testing_detail_crash_handler;
  action.sa_flags = SA_ONSTACK;
  sigemptyset(&action.sa_mask);
  for (std::size_t i = 0; i < std::size(crash_signals); ++i)
    sigaction(crash_signals[i], &action, &previous_actions[i]);
}

#elif defined(TESTING_DETAIL_WINDOWS)

extern "C" inline void testing_detail_crash_handler(int sig) {
  announce_crash(sig);
  std::signal(sig, SIG_DFL);
  std::raise(sig);
}

inline void install_crash_handlers() {
  for (int sig : {SIGSEGV, SIGABRT, SIGFPE, SIGILL})
    std::signal(sig, testing_detail_crash_handler);
}

#else // Emscripten and anything else: no signals to hook.

inline void install_crash_handlers() {}

#endif

// --- Output ----------------------------------------------------------------

enum class Status { run, pass, fail, skip };

inline std::string label(Status status) {
  const bool color = state().color;
  switch (status) {
  case Status::run: return "[ RUN  ]";
  case Status::pass: return color ? "[ \033[32mPASS\033[0m ]" : "[ PASS ]";
  case Status::fail: return color ? "[ \033[1;31mFAIL\033[0m ]" : "[ FAIL ]";
  case Status::skip: return color ? "[ \033[33mSKIP\033[0m ]" : "[ SKIP ]";
  }
  return "";
}

inline std::string duration(std::chrono::steady_clock::duration elapsed) {
  const double ms = std::chrono::duration<double, std::milli>(elapsed).count();
  char buffer[32];
  if (ms < 10)
    std::snprintf(buffer, sizeof buffer, "%.1f ms", ms);
  else if (ms < 10000)
    std::snprintf(buffer, sizeof buffer, "%.0f ms", ms);
  else
    std::snprintf(buffer, sizeof buffer, "%.1f s", ms / 1000);
  return buffer;
}

inline void print_start(const TestCase &test, const Options &options) {
  State &st = state();
  std::lock_guard lock(st.output);
  if (st.interactive) {
    // Shown while the test runs, replaced in place by its result.
    write_out(label(Status::run) + " " + test.name);
    st.line_open = true;
  } else if (!options.quiet) {
    write_out(label(Status::run) + " " + test.name + "\n");
  }
}

inline void print_result(const TestCase &test, Status status,
                         std::string_view detail, const Options &options) {
  State &st = state();
  std::lock_guard lock(st.output);
  const bool show_line = status == Status::fail || !options.quiet;
  std::string out;
  if (st.line_open) {
    out += "\r\033[K"; // erase the "[ RUN  ]" line
    st.line_open = false;
  }
  if (show_line) {
    out += label(status);
    out += ' ';
    out += test.name;
    if (!detail.empty()) {
      out += " (";
      out += detail;
      out += ')';
    }
    out += '\n';
  }
  write_out(out);
}

} // namespace detail

/// Runs the registered tests selected by the command line and returns the
/// process exit code: 0 if everything passed, 1 if anything failed (or no test
/// matched the given patterns), 2 for a usage error.
inline int run(int argc, char **argv) {
  using namespace detail;
  using clock = std::chrono::steady_clock;

  Options options;
  if (const int code = parse(argc, argv, options))
    return code - 1;

  std::vector<const TestCase *> selection;
  for (const auto &test : registry())
    if (selected(options, test.name))
      selection.push_back(&test);

  if (options.list) {
    for (const TestCase *test : selection)
      std::printf("%s\n", test->name);
    return 0;
  }

  State &st = state();
  st.interactive = stdout_is_terminal();
  const char *no_color = std::getenv("NO_COLOR");
  st.color = options.color == 1 ||
             (options.color == -1 && st.interactive &&
              !(no_color && *no_color));
  if (options.crash_handler)
    install_crash_handlers();

  if (selection.empty() &&
      !(options.include.empty() && options.exclude.empty())) {
    std::printf("no tests match the given patterns (%zu registered)\n",
                registry().size());
    return 1;
  }

  int passed = 0, skipped = 0;
  std::vector<const TestCase *> failed;
  const auto suite_start = clock::now();

  for (const TestCase *test : selection) {
    st.crash_prefix = location(test->where) + ": error: crashed with ";
    st.crash_suffix = std::string(" [") + test->name + "]\n";
    st.current.store(test);
    context.clear();
    has_last_check = false;

    print_start(*test, options);
    const int failures_before = failureCount();
    const auto start = clock::now();
    bool was_skipped = false;
    std::string skip_reason;

    auto unexpected = [&](const std::string &what) {
      std::string message = "unexpected exception: " + what;
      if (has_last_check) {
        report_failure(message, test->where);
        std::lock_guard lock(st.output);
        std::string note;
        diagnostic_locked(note, last_check, "note",
                          "last check before the exception");
        write_out(note);
      } else {
        report_failure(message, test->where);
      }
    };

    try {
      test->fn();
    } catch (const FatalCheck &) {
      // The failing check already reported the reason.
    } catch (const SkipTest &skip) {
      was_skipped = true;
      skip_reason = skip.reason;
    } catch (const std::exception &e) {
      unexpected(e.what());
    } catch (...) {
      unexpected("<non-standard exception>");
    }

    const auto elapsed = clock::now() - start;
    st.current.store(nullptr);

    Status status;
    std::string detail = duration(elapsed);
    if (failureCount() != failures_before) {
      status = Status::fail;
      failed.push_back(test);
    } else if (was_skipped) {
      status = Status::skip;
      ++skipped;
      detail = skip_reason.empty() ? "skipped" : skip_reason;
    } else {
      status = Status::pass;
      ++passed;
    }
    print_result(*test, status, detail, options);

    if (options.fail_fast && !failed.empty())
      break;
  }

  const auto total = clock::now() - suite_start;
  const int not_run = static_cast<int>(selection.size()) - passed - skipped -
                      static_cast<int>(failed.size());

  std::string summary = "\n";
  summary += std::to_string(selection.size()) + " tests: " +
             std::to_string(passed) + " passed, " +
             std::to_string(failed.size()) + " failed";
  if (skipped)
    summary += ", " + std::to_string(skipped) + " skipped";
  if (not_run)
    summary += ", " + std::to_string(not_run) + " not run";
  summary += " | " + std::to_string(checkCount()) + " checks, " +
             std::to_string(failureCount()) + " failed | " +
             duration(total) + "\n";
  if (!failed.empty()) {
    summary += "failed tests:\n";
    for (const TestCase *test : failed)
      summary += "  " + std::string(test->name) + "  (" +
                 location(test->where) + ")\n";
  }
  write_out(summary);

  return failed.empty() ? 0 : 1;
}

} // namespace testing

// ---------------------------------------------------------------------------
// Macros
// ---------------------------------------------------------------------------

#define TESTING_DETAIL_CAT2(a, b) a##b
#define TESTING_DETAIL_CAT(a, b) TESTING_DETAIL_CAT2(a, b)

// The location of the check, passed explicitly from each macro. The line is
// always the macro's line. The column depends on the compiler: GCC reports the
// start of the macro invocation, clang its closing parenthesis (there is no
// portable way to get the start column from inside a macro).
#define TESTING_DETAIL_HERE ::std::source_location::current()

/// Defines and self-registers a test. `name` must be a valid identifier and
/// unique within its translation unit.
#define TEST(name)                                                             \
  static void testing_test_##name();                                           \
  static const ::testing::Registrar testing_registrar_##name{                  \
      #name, &testing_test_##name, TESTING_DETAIL_HERE};                                            \
  static void testing_test_##name()

// Boolean checks. CHECK records a failure and continues; REQUIRE also
// abandons the test. All checks are expressions returning whether they
// passed. Variadic so template arguments with commas need no extra parens.
#define CHECK(...)                                                             \
  ::testing::detail::check(static_cast<bool>(__VA_ARGS__), "CHECK",            \
                           #__VA_ARGS__, false, TESTING_DETAIL_HERE)
#define REQUIRE(...)                                                           \
  ::testing::detail::check(static_cast<bool>(__VA_ARGS__), "REQUIRE",          \
                           #__VA_ARGS__, true, TESTING_DETAIL_HERE)
#define CHECK_FALSE(...)                                                       \
  ::testing::detail::check(!static_cast<bool>(__VA_ARGS__), "CHECK_FALSE",     \
                           #__VA_ARGS__, false, TESTING_DETAIL_HERE)
#define REQUIRE_FALSE(...)                                                     \
  ::testing::detail::check(!static_cast<bool>(__VA_ARGS__), "REQUIRE_FALSE",   \
                           #__VA_ARGS__, true, TESTING_DETAIL_HERE)

// Comparisons print both operands on failure. Integers of mixed signedness
// compare mathematically; two C strings compare by content.
#define TESTING_DETAIL_CMP(op, macro, fatal, a, b)                             \
  ::testing::detail::check_compare<::testing::detail::Op::op>(                 \
      (a), (b), macro, #a, #b, fatal, TESTING_DETAIL_HERE)

#define CHECK_EQ(a, b) TESTING_DETAIL_CMP(eq, "CHECK_EQ", false, a, b)
#define CHECK_NE(a, b) TESTING_DETAIL_CMP(ne, "CHECK_NE", false, a, b)
#define CHECK_LT(a, b) TESTING_DETAIL_CMP(lt, "CHECK_LT", false, a, b)
#define CHECK_LE(a, b) TESTING_DETAIL_CMP(le, "CHECK_LE", false, a, b)
#define CHECK_GT(a, b) TESTING_DETAIL_CMP(gt, "CHECK_GT", false, a, b)
#define CHECK_GE(a, b) TESTING_DETAIL_CMP(ge, "CHECK_GE", false, a, b)
#define REQUIRE_EQ(a, b) TESTING_DETAIL_CMP(eq, "REQUIRE_EQ", true, a, b)
#define REQUIRE_NE(a, b) TESTING_DETAIL_CMP(ne, "REQUIRE_NE", true, a, b)
#define REQUIRE_LT(a, b) TESTING_DETAIL_CMP(lt, "REQUIRE_LT", true, a, b)
#define REQUIRE_LE(a, b) TESTING_DETAIL_CMP(le, "REQUIRE_LE", true, a, b)
#define REQUIRE_GT(a, b) TESTING_DETAIL_CMP(gt, "REQUIRE_GT", true, a, b)
#define REQUIRE_GE(a, b) TESTING_DETAIL_CMP(ge, "REQUIRE_GE", true, a, b)

/// |actual - expected| <= tolerance, compared as double. NaN always fails.
#define CHECK_NEAR(actual, expected, tolerance)                                \
  ::testing::detail::check_near((actual), (expected), (tolerance),             \
                                "CHECK_NEAR",                                  \
                                #actual ", " #expected ", " #tolerance, false, TESTING_DETAIL_HERE)
#define REQUIRE_NEAR(actual, expected, tolerance)                              \
  ::testing::detail::check_near((actual), (expected), (tolerance),             \
                                "REQUIRE_NEAR",                                \
                                #actual ", " #expected ", " #tolerance, true, TESTING_DETAIL_HERE)

// Exceptions.
#define CHECK_THROWS(...)                                                      \
  ::testing::detail::check_throws([&] { (void)(__VA_ARGS__); },                \
                                  "CHECK_THROWS", #__VA_ARGS__, false, TESTING_DETAIL_HERE)
#define REQUIRE_THROWS(...)                                                    \
  ::testing::detail::check_throws([&] { (void)(__VA_ARGS__); },                \
                                  "REQUIRE_THROWS", #__VA_ARGS__, true, TESTING_DETAIL_HERE)
#define CHECK_THROWS_AS(expr, ...)                                             \
  ::testing::detail::check_throws_as<__VA_ARGS__>(                             \
      [&] { (void)(expr); }, "CHECK_THROWS_AS", #expr ", " #__VA_ARGS__,       \
      false, TESTING_DETAIL_HERE)
#define REQUIRE_THROWS_AS(expr, ...)                                           \
  ::testing::detail::check_throws_as<__VA_ARGS__>(                             \
      [&] { (void)(expr); }, "REQUIRE_THROWS_AS", #expr ", " #__VA_ARGS__,     \
      true, TESTING_DETAIL_HERE)
#define CHECK_NOTHROW(...)                                                     \
  ::testing::detail::check_nothrow([&] { (void)(__VA_ARGS__); },               \
                                   "CHECK_NOTHROW", #__VA_ARGS__, false, TESTING_DETAIL_HERE)
#define REQUIRE_NOTHROW(...)                                                   \
  ::testing::detail::check_nothrow([&] { (void)(__VA_ARGS__); },               \
                                   "REQUIRE_NOTHROW", #__VA_ARGS__, true, TESTING_DETAIL_HERE)

/// Adds a note to every failure reported while the enclosing scope is alive:
///     for (int i = 0; i < n; ++i) { INFO("i = ", i); CHECK(ok(i)); }
/// At most one INFO or CAPTURE per source line: the hidden variable is named
/// after __LINE__ (__COUNTER__ is a pedantic warning on recent clang).
#define INFO(...)                                                              \
  const ::testing::detail::ScopedContext TESTING_DETAIL_CAT(                   \
      testing_context_, __LINE__) {                                             \
    ::testing::detail::concat(__VA_ARGS__), TESTING_DETAIL_HERE                       \
  }
/// INFO showing an expression and its value: `CAPTURE(i)` -> "i := 3".
#define CAPTURE(expr) INFO(#expr " := ", ::testing::show(expr))

/// Unconditional failure: FAIL abandons the test, FAIL_CHECK continues.
#define FAIL(...)                                                              \
  ::testing::detail::fail_now(::testing::detail::concat(__VA_ARGS__),          \
                              TESTING_DETAIL_HERE)
#define FAIL_CHECK(...)                                                        \
  ::testing::detail::fail_check(::testing::detail::concat(__VA_ARGS__),        \
                                TESTING_DETAIL_HERE)

/// Ends the test early and reports it as skipped (unless it already failed).
#define SKIP(...)                                                              \
  throw ::testing::SkipTest { ::testing::detail::concat(__VA_ARGS__) }

#if defined(TESTING_MAIN)
int main(int argc, char **argv) { return ::testing::run(argc, argv); }
#endif
