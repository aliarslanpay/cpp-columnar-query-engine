include(FetchContent)

set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

# SHA256 computed from the downloaded release archive (885,595 bytes).
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM
  EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(googletest)

add_executable(cqe_tests
  test_bench_harness.cpp
  test_block_index.cpp
  test_block_layout.cpp
  test_block_skip.cpp
  test_column_store.cpp
  test_dataset.cpp
  test_equivalence.cpp
  test_fixtures.cpp
  test_kernels.cpp
  test_kernels_avx2.cpp
  test_row_store.cpp
  test_strategy.cpp
  test_sum_bound.cpp
  test_zone_map.cpp
  test_zone_map_scan.cpp)
target_link_libraries(cqe_tests PRIVATE cqe_bench_support cqe_warnings GTest::gtest_main)

# Tests that run code in OpenMP parallel regions. A separate executable with the `openmp` label,
# so a preset can include or exclude them as a group.
add_executable(cqe_parallel_tests
  test_append.cpp
  test_parallel_execution.cpp
  test_parallel_scan.cpp
  test_strategy_execution.cpp)
target_link_libraries(cqe_parallel_tests PRIVATE cqe cqe_warnings GTest::gtest_main)
if(CQE_OPENMP)
  target_link_libraries(cqe_parallel_tests PRIVATE OpenMP::OpenMP_CXX)
endif()

add_executable(cqe_append_allocation_tests test_append_allocation.cpp)
target_link_options(cqe_append_allocation_tests PRIVATE LINKER:--wrap=_Znwm)
target_link_libraries(cqe_append_allocation_tests PRIVATE cqe cqe_warnings GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(cqe_append_allocation_tests DISCOVERY_MODE PRE_TEST)
gtest_discover_tests(cqe_tests DISCOVERY_MODE PRE_TEST NO_PRETTY_VALUES)

# StrategyExecution.RejectsAvx2WithoutSupport can only run where AVX2 is unavailable, so it is
# registered only in builds with CQE_AVX2=OFF.
set(cqe_parallel_test_filter "*")
if(CQE_AVX2)
  set(cqe_parallel_test_filter "*-StrategyExecution.RejectsAvx2WithoutSupport")
endif()
# LLVM's OpenMP runtime first sizes its team arrays for twice the larger of the processor count
# and OMP_NUM_THREADS. If a later region needs a larger team, libomp 18 leaks the old per-thread
# dispatch buffers while growing the arrays, and LeakSanitizer reports them. The 16-thread tests
# cause this with fewer than 8 processors. OMP_NUM_THREADS=16 makes the arrays large enough from
# the start. It changes no team size, because every tested region requests its own.
gtest_discover_tests(cqe_parallel_tests DISCOVERY_MODE PRE_TEST NO_PRETTY_VALUES
  TEST_FILTER "${cqe_parallel_test_filter}"
  PROPERTIES LABELS openmp ENVIRONMENT OMP_NUM_THREADS=16)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME bench.analyze
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_analyze.py")
add_test(NAME bench.run_script
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_run_benchmarks.py")
if(CQE_BUILD_BENCHMARKS)
  add_test(NAME bench.smoke
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/test_analyze.py"
            --smoke $<TARGET_FILE:cqe_bench>)
endif()
add_test(NAME cqe_environment.smoke
  COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/check_environment.py"
          $<TARGET_FILE:cqe_environment>)
