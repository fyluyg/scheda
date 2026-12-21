# Fuzzing: libFuzzer target (clang only) + a compiler-agnostic replay
# driver that smokes the seed corpus through the same entry point. The
# driver runs as the `fuzz_smoke` ctest on every build, so regressions in
# parsing/render robustness fail CI even without a fuzzing toolchain.

# The libFuzzer binary itself only builds with clang and an explicit
# opt-in; CI smoke coverage does not depend on it.
option(SCHEDA_BUILD_FUZZERS
       "Build the libFuzzer binary (requires clang)" OFF)

add_executable(fuzz_driver fuzz_driver.cpp fuzz_load_render.cpp)
target_link_libraries(fuzz_driver PRIVATE scheda)
add_test(NAME fuzz_smoke
         COMMAND fuzz_driver ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
# The corpus replays an attacker-style runaway-script template through
# the full render path; give the test a little headroom over the ~1s it
# takes the step budget to stop it.
set_tests_properties(fuzz_smoke PROPERTIES TIMEOUT 60)

if(SCHEDA_BUILD_FUZZERS AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  add_executable(fuzz_load_render fuzz_load_render.cpp)
  target_link_libraries(fuzz_load_render PRIVATE scheda)
  target_compile_options(fuzz_load_render PRIVATE -g -O1
                         -fsanitize=fuzzer,address)
  target_link_options(fuzz_load_render PRIVATE -fsanitize=fuzzer,address)
  add_custom_target(fuzz
    COMMAND fuzz_load_render ${CMAKE_CURRENT_SOURCE_DIR}/corpus
            -max_total_time=120
    DEPENDS fuzz_load_render
    COMMENT "Run libFuzzer for 2 minutes over the seed corpus")
endif()
