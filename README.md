# testing-cpp

A small, zero-dependency, header-only test harness for C++20. One header,
no build step, and failures print in the compiler's diagnostic format, so your
editor can jump straight to them.

```cpp
#include <testing/testing.hpp>

TEST(average_of_values) {
  const std::vector<double> values{1, 2, 3, 4};
  REQUIRE_EQ(values.size(), 4u);           // abandons the test on failure
  CHECK_NEAR(average(values), 2.5, 1e-12); // records and keeps going
}
```

```
[ RUN  ] average_of_values
/src/tests/test_stats.cpp:12:3: error: CHECK_NEAR(average(values), 2.5, 1e-12) -> 2.25 vs 2.5 (diff 0.25 > 1e-12) [average_of_values]
[ FAIL ] average_of_values (0.1 ms)

1 tests: 0 passed, 1 failed | 2 checks, 1 failed | 0.2 ms
failed tests:
  average_of_values  (/src/tests/test_stats.cpp:9:1)
```

## Adding it to a project

The library provides two CMake targets:

| Target             | Contents                                                 |
| ------------------ | -------------------------------------------------------- |
| `testing::testing` | The header only. Exactly one `.cpp` must provide `main`. |
| `testing::main`    | The header plus a prebuilt `main()`, like `gtest_main`.  |

**Git submodule or vendored copy:**

```cmake
add_subdirectory(vendor/testing-cpp)
add_executable(tests test_a.cpp test_b.cpp)
target_link_libraries(tests PRIVATE testing::main)
add_test(NAME tests COMMAND tests)
```

**FetchContent:**

```cmake
include(FetchContent)
FetchContent_Declare(testing_cpp
  GIT_REPOSITORY https://github.com/LinkNexus/testing-cpp.git
  GIT_TAG        v1.0.0)
FetchContent_MakeAvailable(testing_cpp)
target_link_libraries(tests PRIVATE testing::main)
```

**Installed** (`cmake --install`): `find_package(testing_cpp REQUIRED)`, then the
same targets.

**Without CMake:** copy `include/testing/testing.hpp`, and in one `.cpp` write:

```cpp
#define TESTING_MAIN
#include <testing/testing.hpp>
```

To write your own `main`, call `return testing::run(argc, argv);`.

When it is consumed as a subproject, the library's own tests and install rules
are off by default (`TESTING_CPP_BUILD_TESTS`, `TESTING_CPP_INSTALL`).

## Writing tests

`TEST(name)` defines and registers a test. The name must be an identifier that
is unique within its file. Tests in different files may share a name.

Each check comes in two forms. `CHECK_*` records a failure and continues.
`REQUIRE_*` also abandons the current test. Every check is an expression that
returns whether it passed, so `if (!CHECK(p)) return;` works.

| Check                                      | Passes when                                    |
| ------------------------------------------ | ---------------------------------------------- |
| `CHECK(expr)` / `CHECK_FALSE(expr)`        | `expr` is true / false                         |
| `CHECK_EQ` `_NE` `_LT` `_LE` `_GT` `_GE` `(a, b)` | the comparison holds; prints both values on failure |
| `CHECK_NEAR(actual, expected, tolerance)`  | `abs(actual - expected) <= tolerance` (NaN fails) |
| `CHECK_THROWS(expr)`                       | `expr` throws anything                         |
| `CHECK_THROWS_AS(expr, Type)`              | `expr` throws `Type` or a type derived from it |
| `CHECK_NOTHROW(expr)`                      | `expr` doesn't throw                           |

Every `CHECK_*` above has a `REQUIRE_*` form.

Other macros:

| Macro                     | Effect                                                                    |
| ------------------------- | ------------------------------------------------------------------------- |
| `INFO("i = ", i)`         | Adds a note to any failure reported while the current scope is alive.     |
| `CAPTURE(expr)`           | Shorthand for an INFO that prints `expr := <value>`.                      |

Put at most one `INFO` or `CAPTURE` on a source line.
| `FAIL(...)`               | Fails and abandons the test.                                              |
| `FAIL_CHECK(...)`         | Fails and continues.                                                      |
| `SKIP(...)`               | Stops the test and reports it as skipped (if nothing has failed yet).     |

Comparison details:

- Integers of mixed signedness compare mathematically, using `std::cmp_*`. So
  `CHECK_LT(-1, 0u)` passes, and `-Wsign-compare` has nothing to warn about.
- Two C strings (`const char *` or string literals) compare by content, not
  by address.
- Floats compare exactly in `CHECK_EQ`. For accumulated values, use
  `CHECK_NEAR`.

### Helper functions

Checks work anywhere, including inside helper functions called from a test. A
`REQUIRE` in a helper abandons the whole test. To report a custom failure:

```cpp
void expectValidWorld(const World &w) {
  if (!w.valid()) {
    testing::fail("world invalid: " + w.describe()); // reported at the caller's line
    throw testing::FatalCheck{};                      // optional: abandon the test
  }
}
```

### How values are printed

`testing::show(value)` renders the values in a failure message. It always
compiles, and it chooses the first rule that applies to the type:

- `bool` → `true`/`false`. `char` → `'a'`. Strings → quoted and escaped.
- `uint8_t`/`int8_t` → numbers, not control characters.
- Enums → their `operator<<` if one exists, otherwise the underlying value.
- Floats → the shortest text that round-trips (`0.1`, `0.30000000000000004`).
- Pointers → the address or `nullptr`.
- Anything with `operator<<`.
- `std::optional`, ranges (`[1, 2, 3]`, truncated after 32 elements), tuples
  and pairs (`(1, 'x')`).
- Anything with a `std::formatter`.
- Anything else → `<unprintable>`.

To print your own type, give it an `operator<<` or a `std::formatter`.

## Running tests

```
./tests [options] [pattern...]

  -l, --list              list matching tests and exit
  -e, --exclude PATTERN   skip tests matching PATTERN (repeatable)
  -f, --fail-fast         stop after the first failing test
  -q, --quiet             only report failures and the summary
      --color, --no-color force colored output on or off (also: NO_COLOR)
      --no-crash-handler  don't install signal handlers
```

A pattern matches as a substring, or as a glob when it contains `*` or `?`. For
example, `./tests rail_` runs every test with `rail_` in its name, and
`./tests 'rail_*' -e slow` runs the tests that start with `rail_` except the
slow ones.

The exit code is `0` when everything passed. It is `1` when any test failed or
no test matched the given patterns, and `2` for a bad command line.

### Output and editors

Every failure is a single line in GCC/clang format:
`file:line:col: error: message [test]`. `INFO` context follows as `note:`
lines. Vim's `:make` or `:cfile`, VS Code's `$gcc` problem matcher and Emacs
compilation-mode all parse these lines without any configuration.

Column numbers depend on the compiler. GCC reports the start of the check;
clang reports the end of the macro call. The line number is exact on both.

### Crashes

Output is flushed after every line, and on a terminal the `[ RUN  ]` line shows
which test is running. If a test crashes (`SIGSEGV`, `SIGABRT`, `SIGTRAP`,
`SIGFPE`, `SIGILL` or `SIGBUS`), a handler prints the crashing test before the
process dies:

```
tests/test_rail.cpp:41:1: error: crashed with SIGSEGV (segmentation fault) [rail_steering]
```

After printing, the handler passes the signal to whatever handled it before.
The exit status therefore doesn't change, and AddressSanitizer and UBSan
reports still appear in full. Use `--no-crash-handler` to turn the handler off.
It is a no-op under Emscripten.

Under Emscripten, output is always plain (no colours and no in-place `[ RUN  ]`
line), because node reports piped output as a terminal.

An unexpected exception fails the test. It is reported at the test's own
location, along with a note pointing at the last check that ran before the
exception was thrown.

## Caveats

- `TEST`, `CHECK` and the other checks are macros, because they need the
  expression's text and static registration. A C++20 module can't export
  macros, so this library ships as a header and not as a module.
- If a macro argument contains a brace initializer with commas, wrap it in
  parentheses: `CHECK_EQ((Vec2{1, 2}), v)`. `CHECK`, `REQUIRE` and the
  `THROWS`/`NOTHROW` checks take variadic arguments, so they don't need this.
- A `REQUIRE` stops the test by throwing `testing::FatalCheck`. A `catch (...)`
  in the code under test will swallow it, and a `REQUIRE` inside a `noexcept`
  function or a destructor will terminate the program.
- Checks may be called from several threads: counters are atomic and output
  is serialized. `INFO` context belongs to the thread that created it.
- The namespace is `testing`, so it can't be linked together with GoogleTest
  in the same binary.

## Migrating from the in-tree `test_harness.h`

The macro names and `testing::FatalCheck` are the same as before, so existing
tests compile unchanged:

1. Replace `#include "test_harness.h"` with `#include <testing/testing.hpp>`.
   Alternatively, keep `test_harness.h` as a one-line forwarding header.
2. Delete `test_main.cpp` and link `testing::main`.

`testing::registry()`, `checkCount()` and `failureCount()` still exist. The
internal `recordCheck`/`recordFailure` functions are gone. Use
`testing::fail(message)` instead.

## Developing

```sh
nix develop            # cmake, ninja, clangd; default compiler
nix develop .#gcc      # same with GCC 15
nix develop .#clang    # same with latest LLVM clang

cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
```

`tests/self_test.cpp` covers behaviour that should pass.
`tests/failure_output.cpp` fails on purpose, and `tests/check_output.cmake`
checks its exact output, crash reports and command-line handling.
