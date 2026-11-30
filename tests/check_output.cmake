# Runs the deliberately failing test binary and asserts on its output.
# Usage: cmake -DEXE=<binary> -P check_output.cmake

function(run_case expected_exit)
  execute_process(COMMAND ${EXE} --no-color ${ARGN}
    OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE code)
  set(out "${out}${err}" PARENT_SCOPE)
  if(expected_exit STREQUAL "crash")
    if(code EQUAL 0 OR code EQUAL 1)
      message(FATAL_ERROR "args '${ARGN}': expected a crash, got exit ${code}\n${out}${err}")
    endif()
  elseif(NOT code STREQUAL expected_exit)
    message(FATAL_ERROR "args '${ARGN}': expected exit ${expected_exit}, got ${code}\n${out}${err}")
  endif()
endfunction()

function(expect pattern)
  if(NOT out MATCHES "${pattern}")
    message(FATAL_ERROR "output does not match:\n  ${pattern}\n--- output ---\n${out}")
  endif()
endfunction()

function(expect_not pattern)
  if(out MATCHES "${pattern}")
    message(FATAL_ERROR "output unexpectedly matches:\n  ${pattern}\n--- output ---\n${out}")
  endif()
endfunction()

set(loc "failure_output\\.cpp:[0-9]+:[0-9]+")

# Everything except the crashing tests.
run_case(1 --exclude crash_)
expect("${loc}: error: CHECK_EQ\\(health, 4\\) -> 3 != 4 \\[fails_eq\\]")
expect("CHECK_EQ\\(std::vector<int>\\(\\{1, 2\\}\\), std::vector<int>\\(\\{1, 3\\}\\)\\) -> \\[1, 2\\] != \\[1, 3\\]")
expect("${loc}: error: CHECK_NEAR\\(-1\\.0f, 1\\.0f, 0\\.001\\) -> -1 vs 1 \\(diff 2 > 0\\.001\\) \\[fails_near\\]")
expect("error: REQUIRE\\(1 == 2\\) \\[fails_require_then_stops\\]")
expect_not("CHECK\\(false\\)")
expect("error: CHECK_LT\\(i, 5\\) -> 7 >= 5 \\[fails_with_context\\]\n[^\n]*${loc}: note: i := 7\n[^\n]*${loc}: note: while checking i")
expect("${loc}: error: unexpected exception: boom \\[fails_unexpected_exception\\]\n[^\n]*${loc}: note: last check before the exception")
expect("CHECK_THROWS_AS\\(throw std::runtime_error\\(\"x\"\\), std::logic_error\\) threw a different exception: x")
expect("CHECK_THROWS\\(0\\) did not throw")
expect("\\[ PASS \\] passes")
expect("\\[ FAIL \\] fails_eq")
expect("7 tests: 1 passed, 6 failed \\| [0-9]+ checks, 8 failed")
expect("failed tests:\n  fails_eq  \\([^\n]*${loc}\\)")

# Crashes name the test that crashed.
run_case(crash crash_segv)
expect("${loc}: error: crashed with SIGSEGV \\(segmentation fault\\) \\[crash_segv\\]")
expect_not("SIGABRT")
run_case(crash crash_abort)
expect("${loc}: error: crashed with SIGABRT \\(abort\\) \\[crash_abort\\]")

# Selection.
run_case(0 passes)
expect("1 tests: 1 passed, 0 failed")
run_case(0 --list "fails_*")
expect("^fails_eq\nfails_near\n")
expect_not("passes")
run_case(1 no_such_test)
expect("no tests match")
run_case(1 --fail-fast)
expect("1 not run|[0-9]+ not run")
run_case(2 --bogus)
